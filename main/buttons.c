#include "buttons.h"
#include "board.h"
#include "nes.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SETTLE_US   12000               // contacts bounce for some ms

static const struct { uint8_t pin; uint16_t bit; } wires[] = {
    { PIN_BUTTON_UP, PAD_UP }, { PIN_BUTTON_DOWN, PAD_DOWN }, { PIN_BUTTON_LEFT, PAD_LEFT }, { PIN_BUTTON_RIGHT, PAD_RIGHT },
    { PIN_BUTTON_A, PAD_A }, { PIN_BUTTON_B, PAD_B }, { PIN_BUTTON_SELECT, PAD_SELECT }, { PIN_BUTTON_START, PAD_START },
    { PIN_BUTTON_MENU, BUTTON_MENU },
};
#define WIRES (int)(sizeof wires / sizeof *wires)

void buttons_init(void)
{
    gpio_config_t cfg = { .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    for (int i = 0; i < WIRES; i++) cfg.pin_bit_mask |= 1ull << wires[i].pin;
    ESP_ERROR_CHECK(gpio_config(&cfg));
}

// A change counts at once, so that nothing is added to the delay; then that button is left alone while it bounces
uint32_t buttons_read(void)
{
    static uint32_t down;
    static int64_t changed[WIRES];
    const int64_t now = esp_timer_get_time();
    for (int i = 0; i < WIRES; i++) {
        const uint32_t is = gpio_get_level(wires[i].pin) ? 0 : wires[i].bit;
        if (is == (down & wires[i].bit) || now - changed[i] < SETTLE_US) continue;
        down ^= wires[i].bit;
        changed[i] = now;
    }
    return down;
}

const char *buttons_test(int pin, int ms)
{
    int i = 0;
    while (i < WIRES && wires[i].pin != pin) i++;
    if (i == WIRES) return "no button on that pin";
    if (!gpio_get_level(pin)) return "it is low already";
    gpio_set_pull_mode(pin, GPIO_PULLDOWN_ONLY);
    vTaskDelay(pdMS_TO_TICKS(ms));
    const bool low = !gpio_get_level(pin);
    gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
    return low ? NULL : "it stays high";
}
