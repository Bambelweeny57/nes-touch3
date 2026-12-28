// Drawing for the menus, into RGB565 pictures in memory. No ESP32 code.
#pragma once
#include <stdint.h>

// Colours are 0xrrggbb
typedef uint32_t colour_t;
typedef struct { int x, y, w, h; } rect_t;
typedef struct { uint16_t *px; int w, h; rect_t dirty; } gfx_t;     // dirty: drawn in since gfx_take_dirty; w 0: nothing

typedef enum { FONT_SMALL, FONT_BIG, FONT_ICONS } font_t;
typedef enum { ALIGN_LEFT, ALIGN_CENTRE, ALIGN_RIGHT } align_t;
// Icons: characters of FONT_ICONS, 24 pixels (tools/font.py)
#define ICON_PLAY       "\x01"
#define ICON_PAD        "\x02"
#define ICON_GEAR       "\x03"
#define ICON_RESET      "\x04"
#define ICON_SPEAKER    "\x05"
#define ICON_SUN        "\x06"
#define ICON_SCREEN     "\x07"
#define ICON_GLOBE      "\x08"
#define ICON_GUN        "\x09"
#define ICON_TURN       "\x0a"
#define ICON_GAUGE      "\x0b"
#define ICON_TICK       "\x0c"
#define ICON_LEFT       "\x0d"
#define ICON_RIGHT      "\x0e"
#define ICON_UP         "\x0f"
#define ICON_FOLDER     "\x10"
#define ICON_BOLT       "\x11"
#define ICON_USB        "\x12"

void gfx_init(const uint8_t *font_bin, const uint8_t *logo_bin);    // main/font.bin, logo.bin (tools/font.py, logo.py)
void gfx_fill(gfx_t *g, rect_t r, colour_t colour);
// The part inside r of a gradient that goes from top to bottom over the lines y to y + h
void gfx_gradient(gfx_t *g, rect_t r, int y, int h, colour_t top, colour_t bottom);
// "Glass": rounded, light falling on the upper part (shine to shine_end), the lower part going from
// body to bottom, and a thin rim: rim_strength of 16 of rim. ink: for text on it
typedef struct { colour_t shine, shine_end, body, bottom, rim; int rim_strength; colour_t ink; } glass_t;
void gfx_glass(gfx_t *g, rect_t r, int radius, const glass_t *look);
// The part inside r of glass that goes over the lines y to y + h: no corners, no rim
void gfx_glass_inside(gfx_t *g, rect_t r, int y, int h, const glass_t *look);
#define LOGO_W 100                   // drawn by tools/logo.py
#define LOGO_H 32
void gfx_logo(gfx_t *g, int x, int y);
// The LCD is slow: only what has changed is sent. Another task may draw meanwhile: what it draws is dirty afterwards
void gfx_dirty(gfx_t *g, rect_t r);
rect_t gfx_take_dirty(gfx_t *g);
int gfx_text_width(font_t font, const char *s);
// One line inside r, centred up and down; what does not fit is cut off with "..."
void gfx_text(gfx_t *g, rect_t r, font_t font, align_t align, colour_t colour, const char *s);
static inline int in_rect(rect_t r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
