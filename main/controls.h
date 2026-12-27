// The pad on the screen, in two panels beside the picture: which buttons the fingers are on, and how it looks. No ESP32 code.
#pragma once
#include <stdbool.h>
#include "gfx.h"
#include "touch_point.h"

#define PANEL_W 112                         // the left one is at x 0, the right one at 368; both 320 high
#define PANEL_H 320
#define PANEL_RIGHT_X 368

// Draws a panel (0: left, 1: right) for these buttons (PAD_ bits of nes.h). changed: only those; ~0: all of it
void controls_draw(gfx_t *g, int panel, uint32_t buttons, uint32_t changed);
uint32_t controls_buttons(const touch_point_t *points, int n);
bool controls_want(const touch_point_t *p);     // is it for the pad, or for the menu
