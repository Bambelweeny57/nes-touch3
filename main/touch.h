// The touch panel, polled: an FT6336, or a GT911 on some boards. Points are in the view's coordinates: 480 x 320, on its side
#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#include "touch_point.h"

esp_err_t touch_init(i2c_master_bus_handle_t bus);
void touch_turn(bool on);                   // the other way up, like display_turn
int touch_read(touch_point_t *points);      // how many fingers, or -1: nothing new
