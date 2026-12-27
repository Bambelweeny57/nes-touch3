// The LCD, used on its side: 480 x 320. It keeps its picture by itself; we send it what has changed, turned
// to the panel's own lines, so that it could be sent in step with the panel's refresh.
// 80 Mbit/s: 5 pixels a microsecond. A NES picture takes 12.3 ms, all of the LCD 30.7.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define VIEW_W 480
#define VIEW_H 320

esp_err_t display_init(void);
void display_backlight(int percent);
void display_turn(bool on);             // the other way up. Everything has to be sent again
// Send w x h pixels to x, y of the view: RGB565, lines of stride pixels. Returns when it has been sent
void display_picture(const uint16_t *px, int stride, int x, int y, int w, int h);
void display_black(int x, int y, int w, int h);
// A copy of all that is sent from now on, VIEW_W x VIEW_H; NULL: no more
void display_copy_to(uint16_t *view);
// Which line the panel is showing, as the chip tells it, or -1. Slow: 30 us or so
int display_scan_line(void);
