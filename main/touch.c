#include "touch.h"
#include "board.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TIMEOUT_MS      20
enum { FT_POINTS = 0x02,                    // how many, then 6 bytes for each: x (2, high first), y (2), weight, area
       GT_STATUS = 0x814e };                // bit 7: new reading, bits 0-3: fingers. Must be cleared after

static const char *TAG = "touch";
static i2c_master_dev_handle_t dev;
static bool gt911, turned;

static esp_err_t read_regs(uint16_t reg, uint8_t *data, size_t n)
{
    const uint8_t r[2] = { reg >> 8, reg };
    return i2c_master_transmit_receive(dev, gt911 ? r : r + 1, gt911 ? 2 : 1, data, n, TIMEOUT_MS);
}

esp_err_t touch_init(i2c_master_bus_handle_t bus)
{
    const gpio_config_t io = { .pin_bit_mask = 1ull << PIN_TOUCH_RST, .mode = GPIO_MODE_OUTPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "reset");
    gpio_set_level(PIN_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(300));         // an FT6336 is slow to start
    static const uint8_t at[3] = { 0x38, 0x5d, 0x14 };
    int i = 0;
    while (i < 3 && i2c_master_probe(bus, at[i], 50) != ESP_OK) i++;
    ESP_RETURN_ON_FALSE(i < 3, ESP_ERR_NOT_FOUND, TAG, "no answer");
    gt911 = i > 0;
    const i2c_device_config_t cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = at[i], .scl_speed_hz = 400000 };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &dev), TAG, "add");
    ESP_LOGI(TAG, "%s at 0x%02x", gt911 ? "GT911" : "FT6336", at[i]);
    return ESP_OK;
}

void touch_turn(bool on) { turned = on; }

static touch_point_t point(int id, int x, int y)    // from the panel's own column and line
{
    if (turned) {
        x = LCD_W - 1 - x;
        y = LCD_H - 1 - y;
    }
    return (touch_point_t){ .id = id, .x = y, .y = LCD_W - 1 - x };
}

int touch_read(touch_point_t *points)
{
    if (!dev) return -1;
    if (!gt911) {                           // always the whole reading, whether it is new or not
        uint8_t d[1 + 6 * TOUCH_MAX];
        if (read_regs(FT_POINTS, d, sizeof d) != ESP_OK) return -1;
        const int n = d[0] & 15;
        if (n > 2) return -1;               // 255 while it starts
        for (int i = 0; i < n; i++) {
            const uint8_t *p = d + 1 + 6 * i;
            points[i] = point(p[2] >> 4, (p[0] & 15) << 8 | p[1], (p[2] & 15) << 8 | p[3]);
        }
        return n;
    }
    uint8_t d[1 + 8 * TOUCH_MAX];           // status, then for each: id, x, y, size (2 bytes each), 0
    if (read_regs(GT_STATUS, d, 1) != ESP_OK || !(d[0] & 0x80)) return -1;
    int n = d[0] & 15;
    if (n > TOUCH_MAX) n = TOUCH_MAX;
    if (n && read_regs(GT_STATUS, d, 1 + 8 * n) != ESP_OK) return -1;
    const uint8_t clear[3] = { GT_STATUS >> 8, GT_STATUS & 0xff, 0 };
    i2c_master_transmit(dev, clear, 3, TIMEOUT_MS);
    for (int i = 0; i < n; i++) {
        const uint8_t *p = d + 1 + 8 * i;
        points[i] = point(p[0], p[1] | p[2] << 8, p[3] | p[4] << 8);
    }
    return n;
}
