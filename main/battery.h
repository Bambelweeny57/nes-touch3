// The AXP2101 power chip: how full the battery is. Only read: what it supplies stays as the board has set it
#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

esp_err_t battery_init(i2c_master_bus_handle_t bus);
int battery_read(bool *charging);       // percent, or -1: no battery, so on USB power, or -2: no answer
