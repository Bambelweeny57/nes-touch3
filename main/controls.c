#include "controls.h"
#include "nes.h"

// Like the NES's own pad: a grey case, a black cross, red round buttons with their letters, dark pills.
// Places are inside a panel
enum { CROSS_X = 56, CROSS_Y = 200, ARM = 16, REACH = 50, DEAD = 9, ROUND = 27 };
#define CROSS_BITS (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)
static const struct { int x, y; uint32_t bit; const char *name; } rounds[2] = { { 29, 236, PAD_B, "B" }, { 82, 184, PAD_A, "A" } };
static const rect_t PILL = { 16, 60, 80, 26 };

static const glass_t SHADOW = { 0x55544f, 0x55544f, 0x55544f, 0x55544f, 0, 0, 0 };
static const glass_t BLACK = { 0x4c4d51, 0x2e2f32, 0x161719, 0x222326, 0xffffff, 5, 0xffffff };
static const glass_t RED = { 0xf07068, 0xd62c2e, 0xb01018, 0xcc2028, 0xffffff, 8, 0xffffff };
static const glass_t LIT = { 0xffffff, 0xf4e8c8, 0xf0c860, 0xffe49a, 0xffffff, 14, 0x202124 };      // pressed

static int square(int v) { return v * v; }

static uint32_t direction(int x, int y)     // from the middle of the cross
{
    if (square(x) + square(y) < square(DEAD)) return 0;
    uint32_t b = 0;                         // eight parts, the diagonal ones a little narrower
    const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax * 2 > ay) b |= x < 0 ? PAD_LEFT : PAD_RIGHT;
    if (ay * 2 > ax) b |= y < 0 ? PAD_UP : PAD_DOWN;
    return b;
}

static uint32_t at(const touch_point_t *p)  // a thumb may stray over the picture: the places are larger than they look
{
    const int right = p->x - PANEL_RIGHT_X;
    if (p->x < PANEL_W && p->y < 110) return p->y > 30 ? PAD_SELECT : 0;
    if (right >= 0 && p->y < 110) return p->y > 30 ? PAD_START : 0;
    if (p->x < 150 && p->y > 120) return direction(p->x - CROSS_X, p->y - CROSS_Y);
    uint32_t b = 0;
    for (int i = 0; i < 2; i++)             // between the two: both
        if (square(right - rounds[i].x) + square(p->y - rounds[i].y) < square(ROUND + 15)) b |= rounds[i].bit;
    return b;
}

uint32_t controls_buttons(const touch_point_t *points, int n)
{
    uint32_t b = 0;
    for (int i = 0; i < n; i++) b |= at(&points[i]);
    return b;
}

bool controls_want(const touch_point_t *p)
{
    return p->x < PANEL_W || p->x >= PANEL_RIGHT_X || at(p);
}

static void back(gfx_t *g, rect_t r) { gfx_gradient(g, r, 0, PANEL_H, 0xdcdad4, 0xaeaca6); }

static void draw_cross(gfx_t *g, uint32_t down)
{
    const int x = CROSS_X, y = CROSS_Y, w = 2 * ARM, all = 2 * REACH;
    static const struct { int x, y; uint32_t bit; } arms[4] = { { 0, -1, PAD_UP }, { 0, 1, PAD_DOWN }, { -1, 0, PAD_LEFT }, { 1, 0, PAD_RIGHT } };
    back(g, (rect_t){ x - REACH, y - REACH, all, all + 3 });
    gfx_glass(g, (rect_t){ x - ARM, y - REACH + 3, w, all }, 5, &SHADOW);
    gfx_glass(g, (rect_t){ x - REACH, y - ARM + 3, all, w }, 5, &SHADOW);
    gfx_glass(g, (rect_t){ x - ARM, y - REACH, w, all }, 5, &BLACK);
    gfx_glass(g, (rect_t){ x - REACH, y - ARM, all, w }, 5, &BLACK);
    gfx_glass_inside(g, (rect_t){ x - ARM, y - ARM, w, w }, y - ARM, w, &BLACK);
    gfx_glass(g, (rect_t){ x - 10, y - 10, 20, 20 }, 10, &(glass_t){ 0x101113, 0x1a1b1d, 0x26272a, 0x36373b, 0, 0, 0 });       // the hollow
    for (int i = 0; i < 4; i++) {
        const int cx = x + arms[i].x * 33, cy = y + arms[i].y * 33;
        if (down & arms[i].bit) gfx_glass(g, (rect_t){ cx - 14, cy - 14, 28, 28 }, 5, &LIT);
        for (int j = 0; j < 8; j++) {       // an arrow, from its point on
            const int px = cx + arms[i].x * (4 - j), py = cy + arms[i].y * (4 - j);
            const rect_t line = arms[i].x ? (rect_t){ px, py - j, 1, 2 * j + 1 } : (rect_t){ px - j, py, 2 * j + 1, 1 };
            gfx_fill(g, line, down & arms[i].bit ? 0x202124 : 0x8a8b90);
        }
    }
}

static void draw_round(gfx_t *g, int i, bool on)
{
    const int x = rounds[i].x, y = rounds[i].y, r = ROUND;
    const rect_t face = { x - r, y - r + (on ? 2 : 0), 2 * r, 2 * r };
    back(g, (rect_t){ x - r, y - r, 2 * r, 2 * r + 3 });
    if (!on) gfx_glass(g, (rect_t){ x - r, y - r + 3, 2 * r, 2 * r }, r, &SHADOW);
    const glass_t *look = on ? &LIT : &RED;
    gfx_glass(g, face, r, look);
    gfx_text(g, face, FONT_BIG, ALIGN_CENTRE, look->ink, rounds[i].name);
}

static void draw_pill(gfx_t *g, bool on)
{
    back(g, (rect_t){ PILL.x, PILL.y, PILL.w, PILL.h + 3 });
    if (!on) gfx_glass(g, (rect_t){ PILL.x, PILL.y + 3, PILL.w, PILL.h }, PILL.h / 2, &SHADOW);
    gfx_glass(g, (rect_t){ PILL.x, PILL.y + (on ? 2 : 0), PILL.w, PILL.h }, PILL.h / 2, on ? &LIT : &BLACK);
}

void controls_draw(gfx_t *g, int panel, uint32_t down, uint32_t changed)
{
    const uint32_t pill = panel ? PAD_START : PAD_SELECT;
    if (changed == ~0u) {
        back(g, (rect_t){ 0, 0, PANEL_W, PANEL_H });
        gfx_text(g, (rect_t){ 0, PILL.y - 24, PANEL_W, 20 }, FONT_SMALL, ALIGN_CENTRE, 0xc8141c, panel ? "START" : "SELECT");
        for (int y = 290; y < 310; y += 6) gfx_fill(g, (rect_t){ 16, y, PANEL_W - 32, 2 }, 0x8c8a85);      // the case's ribs
        gfx_fill(g, (rect_t){ panel ? 0 : PANEL_W - 2, 0, 2, PANEL_H }, 0x55544f);
    }
    if (changed & pill) draw_pill(g, down & pill);
    if (!panel && changed & CROSS_BITS) draw_cross(g, down);
    for (int i = 0; panel && i < 2; i++)
        if (changed & rounds[i].bit) draw_round(g, i, down & rounds[i].bit);
}
