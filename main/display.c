#include "display.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define STRIPES         2
#define STRIPE_PIXELS   (24 * LCD_W)        // 15 KB, 1.5 ms: one is sent while the next is turned

enum { CMD_SLEEP_OUT = 0x11, CMD_INVERT = 0x21, CMD_ON = 0x29, CMD_COLUMNS = 0x2a, CMD_LINES = 0x2b, CMD_WRITE = 0x2c,
       CMD_MORE = 0x3c, CMD_ORDER = 0x36, CMD_SCAN_LINE = 0x45 };

static const char *TAG = "display";
static esp_lcd_panel_io_handle_t io, speeds[3], slow, sense;    // slow: commands before reading; sense: the answers
static uint16_t *stripe[STRIPES];
static SemaphoreHandle_t stripes_free, lock;
static uint16_t *copy;

// The panel's own settings (voltages, gamma), from Waveshare's demo: command, length, data
static const uint8_t panel_setup[] = {
    0x00, 0,                                // the first one is lost: the clock only now goes to its resting level
    0x3a, 1, 0x55,                          // RGB565
    0xf0, 1, 0xc3, 0xf0, 1, 0x96,           // unlock
    0xb4, 1, 0x01,
    0xb6, 3, 0x80, 0x22, 0x3b,              // 480 lines
    0xe8, 8, 0x40, 0x8a, 0x00, 0x00, 0x29, 0x19, 0xa5, 0x33,
    0xc1, 1, 0x06, 0xc2, 1, 0xa7, 0xc5, 1, 0x18,
    0xe0, 14, 0xf0, 0x09, 0x0b, 0x06, 0x04, 0x15, 0x2f, 0x54, 0x42, 0x3c, 0x17, 0x14, 0x18, 0x1b,
    0xe1, 14, 0xe0, 0x09, 0x0b, 0x06, 0x04, 0x03, 0x2b, 0x43, 0x42, 0x3b, 0x16, 0x14, 0x17, 0x1b,
    0xf0, 1, 0x3c, 0xf0, 1, 0x69,           // lock
};

static bool IRAM_ATTR on_sent(esp_lcd_panel_io_handle_t h, esp_lcd_panel_io_event_data_t *e, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(stripes_free, &woken);
    return woken;
}

void display_backlight(int percent)
{
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023 * percent / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static esp_err_t backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    const ledc_channel_config_t channel = {
        .gpio_num = PIN_BACKLIGHT, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0,
    };
    return ledc_channel_config(&channel);
}

// CS is ours: low from the window's address to the last pixel
static void begin(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    gpio_set_level(PIN_LCD_CS, 0);
}

static void end(void)
{
    gpio_set_level(PIN_LCD_CS, 1);
    xSemaphoreGive(lock);
}

static esp_err_t command(uint8_t cmd, const uint8_t *data, int n)
{
    begin();
    const esp_err_t err = esp_lcd_panel_io_tx_param(io, cmd, data, n);
    end();
    return err;
}

esp_err_t display_init(void)
{
    stripes_free = xSemaphoreCreateCounting(STRIPES, STRIPES);
    lock = xSemaphoreCreateMutex();
    for (int i = 0; i < STRIPES; i++) {
        stripe[i] = heap_caps_aligned_alloc(64, STRIPE_PIXELS * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        ESP_RETURN_ON_FALSE(stripe[i], ESP_ERR_NO_MEM, TAG, "stripes");
    }
    ESP_RETURN_ON_ERROR(backlight_init(), TAG, "backlight");
    const gpio_config_t out = { .pin_bit_mask = 1ull << PIN_LCD_RST | 1ull << PIN_LCD_CS, .mode = GPIO_MODE_OUTPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&out), TAG, "pins");
    gpio_set_level(PIN_LCD_CS, 1);
    const spi_bus_config_t bus = {
        .mosi_io_num = PIN_LCD_MOSI, .miso_io_num = PIN_LCD_MISO, .sclk_io_num = PIN_LCD_SCLK, .quadwp_io_num = -1, .quadhd_io_num = -1,
        .max_transfer_sz = STRIPE_PIXELS * 2,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI");
    esp_lcd_panel_io_spi_config_t cfg = {
        .cs_gpio_num = -1, .dc_gpio_num = PIN_LCD_DC, .spi_mode = 3, .pclk_hz = 80 * 1000 * 1000, .trans_queue_depth = STRIPES + 1,
        .on_color_trans_done = on_sent, .lcd_cmd_bits = 8, .lcd_param_bits = 8,
    };
    static const int mhz[3] = { 80, 40, 20 };
    for (int i = 0; i < 3; i++) {
        cfg.pclk_hz = mhz[i] * 1000 * 1000;
        ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI2_HOST, &cfg, &speeds[i]), TAG, "LCD");
    }
    io = speeds[0];
    cfg.pclk_hz = 5 * 1000 * 1000;
    cfg.on_color_trans_done = NULL;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI2_HOST, &cfg, &slow), TAG, "LCD, to read");
    cfg.spi_mode = 2;                       // the panel changes its answer at the rising edge: look at the falling one
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI2_HOST, &cfg, &sense), TAG, "LCD, to read");

    gpio_set_level(PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
    for (const uint8_t *p = panel_setup; p < panel_setup + sizeof panel_setup; p += 2 + p[1])
        ESP_RETURN_ON_ERROR(command(p[0], p + 2, p[1]), TAG, "setup");
    display_turn(false);
    display_set_pal(false);
    ESP_RETURN_ON_ERROR(command(CMD_INVERT, NULL, 0), TAG, "invert");
    ESP_RETURN_ON_ERROR(command(CMD_SLEEP_OUT, NULL, 0), TAG, "wake");
    vTaskDelay(pdMS_TO_TICKS(120));
    display_black(0, 0, VIEW_W, VIEW_H);        // its memory begins with noise
    return command(CMD_ON, NULL, 0);
}

void display_turn(bool on)
{
    // Bits: 80 lines from the bottom, 40 columns from the right, 10 refreshed from the bottom, 08 blue first
    const uint8_t order = 0xd8 ^ (on ? 0xd0 : 0);
    command(CMD_ORDER, &order, 1);
}

// View (x, y) is column y, line 479 - x, as display_turn has the panel count them. px NULL: black
static void send(const uint16_t *px, int stride, int x, int y, int w, int h)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > VIEW_W || y + h > VIEW_H) return;
    begin();
    const int first = LCD_H - x - w, last = LCD_H - 1 - x, right = y + h - 1;
    const uint8_t columns[4] = { y >> 8, y, right >> 8, right }, lines[4] = { first >> 8, first, last >> 8, last };
    esp_lcd_panel_io_tx_param(io, CMD_COLUMNS, columns, 4);
    esp_lcd_panel_io_tx_param(io, CMD_LINES, lines, 4);
    const int most = STRIPE_PIXELS / h;
    for (int at = w, i = 0; at > 0; i ^= 1) {   // from the view's right to its left
        const int n = at < most ? at : most;
        at -= n;
        xSemaphoreTake(stripes_free, portMAX_DELAY);
        uint16_t *const to = stripe[i];
        if (!px) {
            memset(to, 0, n * h * 2);
        } else {
            for (int j = 0; j < h; j++) {       // along the lines of the picture: they are in slow memory
                const uint16_t *from = px + j * stride + at;
                uint16_t *t = to + (n - 1) * h + j;
                for (int k = 0; k < n; k++, t -= h) *t = __builtin_bswap16(from[k]);
            }
        }
        const esp_err_t err = esp_lcd_panel_io_tx_color(io, at + n == w ? CMD_WRITE : CMD_MORE, to, n * h * 2);
        if (err != ESP_OK) xSemaphoreGive(stripes_free);
    }
    for (int i = 0; i < STRIPES; i++) xSemaphoreTake(stripes_free, portMAX_DELAY);     // all sent
    for (int i = 0; i < STRIPES; i++) xSemaphoreGive(stripes_free);
    end();
    if (copy)
        for (int j = 0; j < h; j++) {
            if (px) memcpy(copy + (y + j) * VIEW_W + x, px + j * stride, w * 2);
            else memset(copy + (y + j) * VIEW_W + x, 0, w * 2);
        }
}

void display_picture(const uint16_t *px, int stride, int x, int y, int w, int h) { send(px, stride, x, y, w, h); }
void display_black(int x, int y, int w, int h) { send(NULL, 0, x, y, w, h); }
void display_copy_to(uint16_t *view) { copy = view; }

void display_speed(int which)
{
    begin();
    io = speeds[which % 3];
    end();
}

void display_raw(uint8_t cmd, const uint8_t *data, int n, uint8_t *answer, int answers)
{
    begin();
    esp_lcd_panel_io_tx_param(slow, cmd, data, n);
    if (answers) esp_lcd_panel_io_rx_param(sense, -1, answer, answers);
    end();
}

// Lines in all, with those not seen, and how long one takes: measured
static volatile bool pal;
static int all_lines(void) { return pal ? 480 + 33 : 480 + 34; }
int display_period(void) { return pal ? 19990 : 16643; }

void display_set_pal(bool on)
{
    pal = on;
    const uint8_t unlock[2] = { 0xc3, 0x96 }, lock_again[2] = { 0x3c, 0x69 };
    const uint8_t rate[2] = { on ? 0x90 : 0xb0, 0x10 }, blank[4] = { all_lines() - 482, 2, 0, 4 };
    for (int i = 0; i < 2; i++) command(0xf0, &unlock[i], 1);
    command(0xb1, rate, 2);
    command(0xb5, blank, 4);
    for (int i = 0; i < 2; i++) command(0xf0, &lock_again[i], 1);
}

int display_since(int x)
{
    const int line = display_scan_line();
    if (line < 0) return 0;
    const int lines = line - (LCD_H - 1 - x), all = all_lines();
    return (lines < 0 ? lines + all : lines) * display_period() / all;
}

int display_scan_line(void)
{
    uint8_t d[3] = { 0 };                       // one to throw away, then the line
    begin();
    esp_lcd_panel_io_tx_param(slow, CMD_SCAN_LINE, NULL, 0);
    const esp_err_t err = esp_lcd_panel_io_rx_param(sense, -1, d, 3);
    end();
    return err == ESP_OK ? (d[1] << 8 | d[2]) >> 7 : -1;
}
