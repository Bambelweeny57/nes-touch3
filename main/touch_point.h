#pragma once
#include <stdint.h>
#define TOUCH_MAX 2
typedef struct { uint8_t id; int x, y; } touch_point_t;     // in the view: 480 x 320
