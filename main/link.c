// The PC sends lines of text; some are followed by "size" bytes of data. We answer with lines that
// begin with @, so that they stand out from the log:
//   hello                  @ok nes-touch3 1
//   load size crc          (data) a game
//   put size crc path      (data) a file onto the card
//   picture | lcd          @d base64... lines, then @ok size crc: width, height (2 bytes each), RGB565
//   pad buttons ms         hold these (PAD_ of nes.h, BUTTON_MENU)
//   wire pin ms            pulls a button's pin low, as if it were wired to GND
//   tap x y ms             a finger on the LCD
//   ls path | get path     of the SD card, from its root
//   run path               a game from the card
//   set name value         a setting, by its name in the settings file
//   reset
//   clock n                the LCD's: 0: 80 MHz, 1: 40, 2: 20
//   raw cmd n hex          to the LCD's chip, and n bytes of answer
//   pattern [y]            each pixel tells its place
//   power                  the power chip's 256 registers, and the level of the PWR button's pin
//   off                    as if PWR was held
//   scan                   how the LCD refreshes: a line of numbers, microseconds:line
//   profile                where the game's core is, 20000 times (main/profile.h)
// Anything wrong: @error why
#include "link.h"
#include "battery.h"
#include "board.h"
#include "buttons.h"
#include "display.h"
#include "machine.h"
#include "nes.h"
#include "profile.h"
#include "settings.h"
#include "storage.h"
#include "ui.h"
#include "driver/gpio.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PORT        UART_NUM_0
#define BUFFER      (VIEW_W * VIEW_H * 2 + 4)

static const char *TAG = "link";
static uint8_t *buffer;

static void reply(const char *s)        // in one piece; the log can only come between lines
{
    char line[256];
    const int n = snprintf(line, sizeof line, "\n%s\n", s);
    uart_write_bytes(PORT, line, n);
}

static uint8_t *receive(size_t size, unsigned crc)      // into new memory
{
    uint8_t *to = heap_caps_aligned_alloc(128, size + 4, MALLOC_CAP_SPIRAM);
    if (!to) return NULL;
    size_t got = 0;
    for (int n; got < size && (n = uart_read_bytes(PORT, to + got, size - got < 4096 ? size - got : 4096, pdMS_TO_TICKS(1000))) > 0;) got += n;
    if (got == size && esp_rom_crc32_le(0, to, size) == crc) return to;
    free(to);
    return NULL;
}

static void send(const uint8_t *data, size_t size)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char line[200];
    esp_log_level_set("*", ESP_LOG_NONE);       // nothing in between
    for (size_t at = 0; at < size;) {
        char *p = line + sprintf(line, "@d ");
        for (int i = 0; i < 45 && at < size; i++, at += 3) {
            const int have = size - at < 3 ? size - at : 3;
            const uint32_t v = data[at] << 16 | (have > 1 ? data[at + 1] << 8 : 0) | (have > 2 ? data[at + 2] : 0);
            *p++ = digits[v >> 18];
            *p++ = digits[v >> 12 & 63];
            *p++ = have > 1 ? digits[v >> 6 & 63] : '=';
            *p++ = have > 2 ? digits[v & 63] : '=';
        }
        *p = 0;
        reply(line);
    }
    sprintf(line, "@ok %u %lu", (unsigned)size, (unsigned long)esp_rom_crc32_le(0, data, size));
    reply(line);
    esp_log_level_set("*", ESP_LOG_INFO);
}

static const char *list(const char *path)
{
    DIR *dir = opendir(path);
    if (!dir) return "no such folder";
    size_t n = 0;
    for (struct dirent *e; (e = readdir(dir)) && n < BUFFER - sizeof e->d_name - 2;)
        n += sprintf((char *)buffer + n, "%s%s\n", e->d_name, e->d_type == DT_DIR ? "/" : "");
    closedir(dir);
    send(buffer, n);
    return NULL;
}

static const char *get(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return "no such file";
    const size_t n = fread(buffer, 1, BUFFER, f);
    fclose(f);
    if (n == BUFFER) return "too big";
    send(buffer, n);
    return NULL;
}

static const char *command(const char *line)        // NULL: done, and answered
{
    static const char bad[] = "the data did not arrive";
    char name[32];
    unsigned size, buttons;
    unsigned long crc;
    int x, y, n, at = 0;
    uint16_t *head = (uint16_t *)buffer;
    if (sscanf(line, "load %u %lu", &size, &crc) == 2) {
        uint8_t *file = receive(size, crc);
        if (!file) return bad;
        const char *problem = machine_insert(file, size, "", "");
        if (problem) return problem;
        ui_close_menu();
    } else if (sscanf(line, "put %u %lu %n", &size, &crc, &at) == 2 && at) {
        uint8_t *file = receive(size, crc);
        if (!file) return bad;
        char path[340];
        snprintf(path, sizeof path, STORAGE_ROOT "/%s", line + at);
        FILE *f = fopen(path, "wb");
        const bool good = f && fwrite(file, 1, size, f) == size;
        if (f) fclose(f);
        free(file);
        if (!good) return "cannot write that file";
    } else if (sscanf(line, "pad %u %d", &buttons, &n) == 2) {
        ui_press(buttons, n);
    } else if (sscanf(line, "wire %d %d", &x, &n) == 2) {
        const char *problem = buttons_test(x, n);
        if (problem) return problem;
    } else if (sscanf(line, "tap %d %d %d", &x, &y, &n) == 3) {
        ui_tap(x, y, n);
    } else if (!strncmp(line, "ls ", 3) || !strncmp(line, "get ", 4) || !strncmp(line, "run ", 4)) {
        char path[340];
        snprintf(path, sizeof path, STORAGE_ROOT "/%s", strchr(line, ' ') + 1);
        if (line[0] == 'l' && path[strlen(path) - 1] == '/') path[strlen(path) - 1] = 0;
        if (line[0] == 'l') return list(path);
        if (line[0] == 'g') return get(path);
        const char *problem = ui_load(path);
        if (problem) return problem;
    } else if (sscanf(line, "set %31s %d", name, &n) == 2) {
        int i = 0;
        while (i < SETTINGS_COUNT && strcmp(settings_info[i].key, name)) i++;
        if (i == SETTINGS_COUNT) return "no such setting";
        setting_set(i, n);
    } else if (!strcmp(line, "reset")) {
        machine_reset();
    } else if (!strcmp(line, "picture")) {
        head[0] = NES_W;
        head[1] = NES_H;
        memcpy(head + 2, ui_picture(), NES_W * NES_H * 2);
        send(buffer, NES_W * NES_H * 2 + 4);
        return NULL;
    } else if (!strcmp(line, "lcd")) {
        head[0] = VIEW_W;
        head[1] = VIEW_H;
        ui_read_lcd(head + 2);
        send(buffer, VIEW_W * VIEW_H * 2 + 4);
        return NULL;
    } else if (sscanf(line, "clock %d", &n) == 1) {
        display_speed(n);
    } else if (sscanf(line, "raw %x %d %n", &buttons, &n, &at) == 2 && at) {
        static uint8_t d[64];
        int k = 0;
        for (const char *p = line + at; k < 64 && sscanf(p, "%2hhx", &d[k]) == 1; p += 2) k++;
        display_raw(buttons, d, k, buffer, n);
        if (n) { send(buffer, n); return NULL; }
    } else if (!strncmp(line, "pattern", 7)) {      // each pixel tells its place: x, or y with "pattern y"
        uint16_t *p = (uint16_t *)buffer;
        for (int i = 0; i < VIEW_W * VIEW_H; i++) p[i] = line[7] ? i / VIEW_W : i % VIEW_W;
        display_picture(p, VIEW_W, 0, 0, VIEW_W, VIEW_H);
    } else if (!strcmp(line, "off")) {
        ui_switch_off();
    } else if (!strcmp(line, "power")) {            // the power chip's registers, then the PWR button's pin
        battery_registers(buffer);
        buffer[256] = gpio_get_level(PIN_POWER_KEY);
        send(buffer, 257);
        return NULL;
    } else if (!strcmp(line, "scan")) {
        const int64_t t = esp_timer_get_time();
        size_t at = 0;
        for (int i = 0; i < 1000; i++) {
            const int scan = display_scan_line();
            at += sprintf((char *)buffer + at, "%d:%d ", (int)(esp_timer_get_time() - t), scan);
        }
        send(buffer, at);
        return NULL;
    } else if (!strcmp(line, "profile")) {
        size_t bytes;
        const uint32_t *p = profile_take(&bytes);
        if (!p) return "no profile";
        send((const uint8_t *)p, bytes);
        return NULL;
    } else if (strcmp(line, "hello")) {
        return "unknown command";
    }
    reply("@ok nes-touch3 1");
    return NULL;
}

static void link_task(void *arg)
{
    char line[400];
    int n = 0;
    for (;;) {
        uint8_t c;
        if (uart_read_bytes(PORT, &c, 1, portMAX_DELAY) != 1) continue;
        if (c != '\n') {
            if (n < (int)sizeof line - 1) line[n++] = c;
            continue;
        }
        line[n] = 0;
        const char *problem = n ? command(line) : NULL;
        n = 0;
        if (problem) {
            snprintf(line, sizeof line, "@error %s", problem);
            reply(line);
        }
    }
}

esp_err_t link_init(void)
{
    buffer = heap_caps_malloc(BUFFER, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(buffer, ESP_ERR_NO_MEM, TAG, "no PSRAM");
    ESP_RETURN_ON_ERROR(uart_driver_install(PORT, 32768, 0, 0, NULL, 0), TAG, "UART");
    // Its own buffer has 128 bytes, 0.6 ms: ask to have it emptied well before it is full
    ESP_RETURN_ON_ERROR(uart_set_rx_full_threshold(PORT, 48), TAG, "UART");
    // Below the others: it only gets the time they leave
    return xTaskCreatePinnedToCore(link_task, "link", 6144, NULL, 2, NULL, 0) ? ESP_OK : ESP_ERR_NO_MEM;
}
