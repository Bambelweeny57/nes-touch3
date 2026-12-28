#include "battery.h"
#include "board.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

enum { ADDRESS = 0x34, REG_STATUS = 0x00, REG_PERCENT = 0xa4, REG_CONFIG = 0x10, REG_KEY_TIMES = 0x27 };
static i2c_master_dev_handle_t dev;

static bool read_reg(uint8_t reg, uint8_t *to, int n) { return i2c_master_transmit_receive(dev, &reg, 1, to, n, 20) == ESP_OK; }
static bool write_reg(uint8_t reg, uint8_t v) { return i2c_master_transmit(dev, (uint8_t[]){ reg, v }, 2, 20) == ESP_OK; }

esp_err_t battery_init(i2c_master_bus_handle_t bus)
{
    const gpio_config_t key = { .pin_bit_mask = 1ull << PIN_POWER_KEY, .mode = GPIO_MODE_INPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&key), "battery", "PWR button");
    ESP_RETURN_ON_ERROR(i2c_master_probe(bus, ADDRESS, 50), "battery", "no answer");
    const i2c_device_config_t cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = ADDRESS, .scl_speed_hz = 400000 };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &dev), "battery", "bus");
    uint8_t times;                      // hold PWR half a second to switch on, not 1/8: not by accident
    if (read_reg(REG_KEY_TIMES, &times, 1)) write_reg(REG_KEY_TIMES, (times & ~3) | 1);
    return ESP_OK;
}

int battery_read(bool *charging)
{
    uint8_t status[2], percent;
    *charging = false;
    if (!dev || !read_reg(REG_STATUS, status, 2)) return -2;
    if (!(status[0] & 0x08)) return -1;
    if (!read_reg(REG_PERCENT, &percent, 1)) return -2;
    *charging = (status[1] >> 5 & 3) == 1;
    return percent > 100 ? 100 : percent;
}

bool battery_key(void) { return gpio_get_level(PIN_POWER_KEY); }

void battery_off(void)
{
    uint8_t v;
    for (int i = 0; dev && i < 3; i++) {
        if (read_reg(REG_CONFIG, &v, 1)) write_reg(REG_CONFIG, v | 1);
        vTaskDelay(pdMS_TO_TICKS(300));
    }
}

void battery_registers(uint8_t to[256])
{
    for (int i = 0; i < 256; i++)
        if (!dev || !read_reg(i, &to[i], 1)) to[i] = 0xff;
}
