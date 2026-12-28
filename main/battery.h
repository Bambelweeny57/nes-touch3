// The AXP2101 power chip: how full the battery is, the PWR button, and switching off. What it supplies stays as the board has set it
#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

esp_err_t battery_init(i2c_master_bus_handle_t bus);
int battery_read(bool *charging);       // percent, or -1: no battery, so on USB power, or -2: no answer
bool battery_key(void);                 // the PWR button is down
void battery_off(void);                 // everything off, until PWR is held or USB plugged in. Returns only if that did not work
void battery_registers(uint8_t to[256]);  // all of the chip's, for tests; ff: no answer
