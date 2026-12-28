#include "battery.h"
#include "esp_check.h"

enum { ADDRESS = 0x34, REG_STATUS = 0x00, REG_PERCENT = 0xa4 };
static i2c_master_dev_handle_t dev;

esp_err_t battery_init(i2c_master_bus_handle_t bus)
{
    ESP_RETURN_ON_ERROR(i2c_master_probe(bus, ADDRESS, 50), "battery", "no answer");
    const i2c_device_config_t cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = ADDRESS, .scl_speed_hz = 400000 };
    return i2c_master_bus_add_device(bus, &cfg, &dev);
}

static bool read_reg(uint8_t reg, uint8_t *to, int n) { return i2c_master_transmit_receive(dev, &reg, 1, to, n, 20) == ESP_OK; }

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
