#include "menu.h"
#include "settings.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

// The console's grey case, black panels and red lettering
#define BACK_TOP    0xdcdad4
#define BACK_BOTTOM 0xb4b2ac
#define RED         0xc8141c
#define TEXT        0xffffff
#define INK         0x202124
#define SOFT        0xa8aab0
static const glass_t PANEL = { 0x4a4b50, 0x38393d, 0x242528, 0x2e2f33, 0xffffff, 3, TEXT };
static const glass_t BUTTON = { 0x5c5d62, 0x3c3d41, 0x1c1d1f, 0x2e2f32, 0xffffff, 6, TEXT };
static const glass_t KEY = { 0xffffff, 0xe6e4de, 0xc2c0ba, 0xd8d6d0, 0xffffff, 12, INK };             // a light one, on a panel
static const glass_t PRESSED = { 0x80120e, 0x9c1a18, 0xb8201e, 0xe43a34, 0xffffff, 6, TEXT };          // lit from below: pushed in
static const glass_t FOCUS = { 0xf47068, 0xd8282a, 0xa80c14, 0xd02028, 0xffffff, 12, TEXT };           // where the real buttons are
static const glass_t ON = { 0xffffff, 0xe6e4de, 0xc2c0ba, 0xd8d6d0, 0x000000, 6, INK };
static const glass_t OFF = { 0x46474b, 0x3a3b3f, 0x2c2d30, 0x343538, 0xffffff, 2, 0x5e5f64 };

// ---- The bar. Each button's icon has a colour of the European Super Nintendo's buttons

enum { GAMES, CONTROLS, SETTINGS, RESET, BAR_BUTTONS };
static const struct { const char *name, *icon; colour_t colour; } bar_buttons[BAR_BUTTONS] = {
    { "Games", ICON_PLAY, 0xff4a48 }, { "Controls", ICON_PAD, 0xffd030 }, { "Settings", ICON_GEAR, 0x34cc74 }, { "Reset", ICON_RESET, 0x5c9cff },
};

static rect_t bar_rect(int b) { return (rect_t){ 6 + b * 91, 6, 85, MENU_BAR_H - 15 }; }

// ---- The Settings page

#define HEAD_H      42
#define ROW_H       39
#define ROWS        7
_Static_assert(SETTINGS_SHOWN <= ROWS, "the page is full");
// Buttons: < and > for each row, then these
enum { CLOSE = 2 * SETTINGS_SHOWN, DEFAULTS, PAGE_BUTTONS };

static rect_t row_rect(int row) { return (rect_t){ 6, HEAD_H + 2 + row * ROW_H, MENU_W - 12, ROW_H - 4 }; }

static rect_t page_rect(int b)
{
    if (b == CLOSE) return (rect_t){ 286, 5, 84, HEAD_H - 12 };
    if (b == DEFAULTS) return (rect_t){ 172, 5, 108, HEAD_H - 12 };
    const rect_t r = row_rect(b / 2);
    return (rect_t){ b & 1 ? r.x + r.w - 56 : r.x + r.w - 240, r.y + 2, 54, r.h - 7 };
}

static bool can_step(int b)             // < and >: not at the end already
{
    return b & 1 ? setting(b / 2) < settings_info[b / 2].count - 1 : setting(b / 2) > 0;
}

// ---- Drawing

// The background inside r: buttons have soft corners, so it has to be put back before each is drawn
static void back(gfx_t *g, rect_t r) { gfx_gradient(g, r, 0, g->h, BACK_TOP, BACK_BOTTOM); }

// A button's face: a shadow under it, or, pressed, moved down onto that. Returns where its text goes
static rect_t face(gfx_t *g, rect_t r, const glass_t *look)
{
    static const glass_t shadow = { 0x505050, 0x505050, 0x505050, 0x505050, 0, 0, 0 };
    if (look == &PRESSED) r.y += 1;
    else gfx_glass(g, (rect_t){ r.x, r.y + 2, r.w, r.h }, 8, &shadow);
    gfx_glass(g, r, 8, look);
    return r;
}

static void icon_and_text(gfx_t *g, rect_t r, colour_t colour, const char *icon, const char *s)
{
    int w = gfx_text_width(FONT_ICONS, icon) + 3 + gfx_text_width(FONT_SMALL, s), x = r.x + (r.w - w) / 2;
    gfx_text(g, (rect_t){ x, r.y, 24, r.h }, FONT_ICONS, ALIGN_LEFT, colour, icon);
    gfx_text(g, (rect_t){ x, r.y, w, r.h }, FONT_SMALL, ALIGN_RIGHT, colour, s);
}

static void draw_bar_button(menu_t *m, int b)
{
    gfx_t *g = &m->bar;
    rect_t r = bar_rect(b);
    const bool pressed = m->view == MENU_BAR && m->down == b && m->inside, sure = b == RESET && m->sure;
    const bool on = b == CONTROLS && setting(SET_CONTROLS);
    back(g, (rect_t){ r.x, r.y, r.w, r.h + 2 });
    const glass_t *look = pressed ? &PRESSED : sure || m->focus == b ? &FOCUS : &BUTTON;
    r = face(g, r, look);
    gfx_text(g, (rect_t){ r.x, r.y + 5, r.w, 24 }, FONT_ICONS, ALIGN_CENTRE, look == &BUTTON ? bar_buttons[b].colour : TEXT, bar_buttons[b].icon);
    gfx_text(g, (rect_t){ r.x, r.y + 31, r.w, 18 }, FONT_SMALL, ALIGN_CENTRE, look->ink, sure ? "Sure?" : bar_buttons[b].name);
    if (b == CONTROLS) gfx_glass(g, (rect_t){ r.x + r.w - 14, r.y + 6, 8, 8 }, 4, on ? &ON : &OFF);      // a lamp
}

// Under the logo: a battery filled to its level, a bolt over it while it charges, and the percentage;
// without a battery the USB sign
static void draw_battery(menu_t *m)
{
    enum { W = 30, H = 15, NUB = 3, GAP = 5 };
    static const colour_t GREEN = 0x2cb04c, AMBER = 0xf0a020, DARK_GREEN = 0x168038;
    gfx_t *g = &m->bar;
    const rect_t r = { MENU_W - LOGO_W - 6, 41, LOGO_W, 20 };
    back(g, r);
    if (m->battery == -1) gfx_text(g, r, FONT_ICONS, ALIGN_CENTRE, DARK_GREEN, ICON_USB);
    if (m->battery < 0) return;
    char s[16];
    snprintf(s, sizeof s, "%d%%", m->battery);
    const int text = gfx_text_width(FONT_SMALL, s), x = r.x + (r.w - W - NUB - GAP - text) / 2, y = r.y + (r.h - H) / 2;
    static const glass_t body = { INK, INK, INK, INK, INK, 0, TEXT };
    gfx_glass(g, (rect_t){ x, y, W, H }, 3, &body);
    gfx_fill(g, (rect_t){ x + W, y + 4, NUB - 1, H - 8 }, INK);
    const int full = (m->battery * (W - 4) + 99) / 100;         // a little is left until it is 0
    gfx_fill(g, (rect_t){ x + 2, y + 2, full, H - 4 }, m->battery <= 12 ? RED : m->battery <= 30 ? AMBER : GREEN);
    if (m->charging) gfx_text(g, (rect_t){ x, y, W, H }, FONT_ICONS, ALIGN_CENTRE, TEXT, ICON_BOLT);
    gfx_text(g, (rect_t){ x + W + NUB + GAP, r.y, text, r.h }, FONT_SMALL, ALIGN_LEFT, m->battery <= 12 && !m->charging ? RED : INK, s);
}

static void draw_bar(menu_t *m)
{
    gfx_t *g = &m->bar;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_BAR_H });
    gfx_logo(g, MENU_W - LOGO_W - 6, 6);
    draw_battery(m);
    gfx_fill(g, (rect_t){ 0, MENU_BAR_H - 3, MENU_W, 2 }, RED);
    gfx_fill(g, (rect_t){ 0, MENU_BAR_H - 1, MENU_W, 1 }, 0);
    for (int b = 0; b < BAR_BUTTONS; b++) draw_bar_button(m, b);
}

static void draw_head(gfx_t *g, const char *icon, const char *title, int w)
{
    back(g, (rect_t){ 0, 0, MENU_W, MENU_PAGE_H });
    gfx_logo(g, MENU_W - LOGO_W - 4, 4);
    gfx_text(g, (rect_t){ 8, 0, 26, HEAD_H - 2 }, FONT_ICONS, ALIGN_LEFT, RED, icon);
    gfx_text(g, (rect_t){ 38, 0, w, HEAD_H - 2 }, FONT_BIG, ALIGN_LEFT, RED, title);
}

static const glass_t *look_of(const menu_t *m, int b, const glass_t *normal)
{
    return m->down == b && m->inside ? &PRESSED : m->focus == b ? &FOCUS : normal;
}

static void draw_page_button(menu_t *m, int b)
{
    gfx_t *g = &m->page;
    rect_t r = page_rect(b);
    const rect_t under = { r.x, r.y, r.w, r.h + 2 };
    if (b < CLOSE) {
        const rect_t row = row_rect(b / 2);
        gfx_glass_inside(g, under, row.y, row.h, &PANEL);
        const glass_t *look = look_of(m, b, &KEY);
        if (look != &FOCUS && !can_step(b)) look = &OFF;
        r = face(g, r, look);
        gfx_text(g, r, FONT_ICONS, ALIGN_CENTRE, look->ink, b & 1 ? ICON_RIGHT : ICON_LEFT);
        return;
    }
    back(g, under);
    const glass_t *look = look_of(m, b, &BUTTON);
    r = face(g, r, look);
    if (b == CLOSE) icon_and_text(g, r, look->ink, ICON_TICK, "Done");
    else icon_and_text(g, r, look->ink, ICON_RESET, "Defaults");
}

static void draw_value(menu_t *m, int row)
{
    char s[32];
    const rect_t l = page_rect(2 * row), r = page_rect(2 * row + 1), p = row_rect(row);
    const rect_t v = { l.x + l.w, l.y, r.x - l.x - l.w, l.h };
    setting_text(row, s, sizeof s);
    gfx_glass_inside(&m->page, v, p.y, p.h, &PANEL);
    gfx_text(&m->page, v, FONT_SMALL, ALIGN_CENTRE, TEXT, s);
    draw_page_button(m, 2 * row);
    draw_page_button(m, 2 * row + 1);
}

static void draw_settings(menu_t *m)
{
    gfx_t *g = &m->page;
    draw_head(g, ICON_GEAR, "Settings", 130);
    for (int row = 0; row < SETTINGS_SHOWN; row++) {
        const setting_info_t *s = &settings_info[row];
        const rect_t r = row_rect(row);
        gfx_glass(g, r, 8, &PANEL);
        gfx_text(g, (rect_t){ r.x + 8, r.y, 24, r.h }, FONT_ICONS, ALIGN_LEFT, bar_buttons[row & 3].colour, s->icon);
        gfx_text(g, (rect_t){ r.x + 42, r.y, 184, r.h }, FONT_SMALL, ALIGN_LEFT, TEXT, s->name);
        draw_value(m, row);
    }
    draw_page_button(m, CLOSE);
    draw_page_button(m, DEFAULTS);
    if (m->no_card) gfx_text(g, (rect_t){ 172, 34, 200, 12 }, FONT_SMALL, ALIGN_CENTRE, RED, "No SD card: not kept");
}

// ---- The Games page: a list to drag, a strip at its right that shows the letter and goes far, and two buttons

enum { G_CLOSE = ROWS, G_UP, GAMES_BUTTONS };
#define LIST_W  432
static const rect_t STRIP = { 446, HEAD_H + 2, 30, ROWS * ROW_H - 4 };

static rect_t games_rect(int b)
{
    if (b < ROWS) return (rect_t){ 6, HEAD_H + 2 + b * ROW_H, LIST_W, ROW_H - 5 };
    return b == G_CLOSE ? page_rect(CLOSE) : (rect_t){ 212, 5, 68, HEAD_H - 12 };
}

static int last_top(const menu_t *m) { return m->files->count > ROWS ? m->files->count - ROWS : 0; }
static bool at_root(const menu_t *m) { return !m->folder[m->root]; }

static bool games_has(const menu_t *m, int b)
{
    if (b < ROWS) return m->top + b < m->files->count;
    return b != G_UP || !at_root(m);
}

static char letter_of(const menu_t *m, int i)       // what a file's name is sorted by
{
    if (i >= m->files->count || files_kind(m->files, i) == FILE_FOLDER) return 0;
    return toupper((unsigned char)m->files->name[i][0]);
}

static void draw_games_button(menu_t *m, int b)
{
    gfx_t *g = &m->page;
    rect_t r = games_rect(b);
    back(g, (rect_t){ r.x, r.y, r.w, r.h + 2 });
    if (!games_has(m, b)) return;
    const glass_t *look = look_of(m, b, &BUTTON);
    r = face(g, r, look);
    if (b == G_CLOSE) {
        icon_and_text(g, r, look->ink, ICON_TICK, "Close");
    } else if (b == G_UP) {
        icon_and_text(g, r, look->ink, ICON_UP, "Up");
    } else {
        const int i = m->top + b;
        const bool folder = files_kind(m->files, i) == FILE_FOLDER;
        gfx_text(g, (rect_t){ r.x + 8, r.y, 24, r.h }, FONT_ICONS, ALIGN_LEFT, look != &BUTTON ? look->ink : bar_buttons[folder ? 1 : 0].colour,
                 folder ? ICON_FOLDER : ICON_PLAY);
        gfx_text(g, (rect_t){ r.x + 38, r.y, r.w - 44, r.h }, FONT_SMALL, ALIGN_LEFT, look->ink, m->files->name[i]);
    }
}

static void draw_strip(menu_t *m)
{
    enum { THUMB = 44 };
    gfx_t *g = &m->page;
    back(g, STRIP);
    if (!last_top(m)) return;
    gfx_glass(g, STRIP, 8, &PANEL);
    const rect_t t = { STRIP.x + 2, STRIP.y + 2 + (STRIP.h - 4 - THUMB) * m->top / last_top(m), STRIP.w - 4, THUMB };
    const glass_t *look = m->drag == DRAG_STRIP ? &PRESSED : &KEY;
    gfx_glass(g, t, 7, look);
    const char s[2] = { letter_of(m, m->top) };
    gfx_text(g, t, s[0] ? FONT_BIG : FONT_ICONS, ALIGN_CENTRE, look == &KEY ? RED : TEXT, s[0] ? s : ICON_FOLDER);
}

static void draw_list(menu_t *m)
{
    if (m->message) {                   // in place of the files, until something is touched
        back(&m->page, (rect_t){ 0, HEAD_H + 2, MENU_W, ROWS * ROW_H });
        gfx_glass(&m->page, (rect_t){ 40, 130, MENU_W - 80, 70 }, 10, &PANEL);
        gfx_text(&m->page, (rect_t){ 46, 130, MENU_W - 92, 70 }, FONT_SMALL, ALIGN_CENTRE, TEXT, m->message);
        return;
    }
    for (int b = 0; b < ROWS; b++) draw_games_button(m, b);
    draw_strip(m);
    if (!m->files->count) gfx_text(&m->page, (rect_t){ 0, 140, MENU_W, 50 }, FONT_BIG, ALIGN_CENTRE, INK, "No games in here");
}

static void draw_games(menu_t *m)
{
    draw_head(&m->page, ICON_PLAY, at_root(m) ? "SD card" : strrchr(m->folder, '/') + 1, 170);
    draw_games_button(m, G_CLOSE);
    draw_games_button(m, G_UP);
    draw_list(m);
}

static void scroll_to(menu_t *m, int top)
{
    if (top > last_top(m)) top = last_top(m);
    if (top < 0) top = 0;
    if (top == m->top) return;
    m->top = top;
    draw_list(m);
}

static void open_folder(menu_t *m)      // m->folder has changed
{
    m->top = 0;
    m->chosen = -1;
    m->message = files_read(m->files, m->folder) ? NULL : "Cannot read the SD card";
}

static void first_focus(menu_t *m) { m->focus = !m->keys ? -1 : games_has(m, 0) ? 0 : G_CLOSE; }

void menu_games(menu_t *m, const char *root, const char *start, const char *problem)
{
    m->view = MENU_GAMES;
    m->message = problem;
    m->drag = DRAG_NOTHING;
    m->root = strlen(root);
    if (problem) {
        m->files->count = m->top = 0;
        snprintf(m->folder, sizeof m->folder, "%s", root);  // the next card may be another one
    } else {
        const int top = m->top;
        if (m->folder[0] && !at_root(m) && files_read(m->files, m->folder)) {
            m->top = top < last_top(m) ? top : last_top(m);
        } else {
            snprintf(m->folder, sizeof m->folder, "%s", start);
            open_folder(m);
            if (m->message) {                               // there is no such folder on this card
                snprintf(m->folder, sizeof m->folder, "%s", root);
                open_folder(m);
            }
        }
    }
    first_focus(m);
    const int last = m->chosen - m->top;                    // begin where the last game was
    if (m->focus == 0 && last > 0 && last < ROWS && games_has(m, last)) m->focus = last;
    draw_games(m);
}

bool menu_path(const menu_t *m, char *out, int size)
{
    return snprintf(out, size, "%s/%s", m->folder, m->files->name[m->chosen]) < size;
}

void menu_loaded(menu_t *m, const char *problem)
{
    m->message = problem;
    if (problem) draw_games(m);
    else m->view = MENU_CLOSED;
}

static menu_action_t games_tap(menu_t *m, int b)
{
    if (b == G_CLOSE) {
        m->view = MENU_CLOSED;
        m->message = NULL;
        return MENU_NOTHING;
    }
    if (b == G_UP) {
        *strrchr(m->folder, '/') = 0;
        open_folder(m);
    } else {
        m->chosen = m->top + b;
        if (files_kind(m->files, m->chosen) != FILE_FOLDER) return MENU_LOAD;
        const int n = strlen(m->folder);
        if (snprintf(m->folder + n, sizeof m->folder - n, "/%s", m->files->name[m->chosen]) >= (int)sizeof m->folder - n) {
            m->folder[n] = 0;
            m->message = "That name is too long";
        } else {
            open_folder(m);
        }
    }
    first_focus(m);
    draw_games(m);
    return MENU_NOTHING;
}

// ---- Touch, and real buttons

static int button_count(const menu_t *m)
{
    return m->view == MENU_BAR ? BAR_BUTTONS : m->view == MENU_SETTINGS ? PAGE_BUTTONS : m->view == MENU_GAMES ? GAMES_BUTTONS : 0;
}

static bool has(const menu_t *m, int b) { return m->view != MENU_GAMES || (games_has(m, b) && !(m->message && b < ROWS)); }

static rect_t rect_of(const menu_t *m, int b)
{
    return m->view == MENU_BAR ? bar_rect(b) : m->view == MENU_SETTINGS ? page_rect(b) : games_rect(b);
}

static int button_at(const menu_t *m, int x, int y)
{
    for (int b = 0; b < button_count(m); b++) {
        rect_t r = rect_of(m, b);
        r = (rect_t){ r.x - 3, r.y - 3, r.w + 6, r.h + 7 };     // the gaps between them count too
        if (has(m, b) && in_rect(r, x, y)) return b;
    }
    return -1;
}

static void redraw(menu_t *m, int b)
{
    if (b < 0) return;
    if (m->view == MENU_BAR) draw_bar_button(m, b);
    else if (m->view == MENU_SETTINGS) draw_page_button(m, b);
    else if (m->view == MENU_GAMES && !(m->message && b < ROWS)) draw_games_button(m, b);
}

static menu_action_t bar_tap(menu_t *m, int b)
{
    const bool was_sure = m->sure;
    if (b == CONTROLS) setting_set(SET_CONTROLS, !setting(SET_CONTROLS));
    m->sure = b == RESET && !was_sure;
    if (m->sure || was_sure) draw_bar_button(m, RESET);
    if (m->sure) return MENU_NOTHING;               // it asks first
    m->view = MENU_CLOSED;
    if (b == SETTINGS) {
        m->view = MENU_SETTINGS;
        m->focus = m->keys ? 0 : -1;
        draw_settings(m);
    }
    return b == GAMES ? MENU_OPEN_GAMES : b == RESET ? MENU_RESET : MENU_NOTHING;
}

static void page_tap(menu_t *m, int b)
{
    if (b == CLOSE) {
        m->view = MENU_CLOSED;
    } else if (b == DEFAULTS) {
        settings_defaults();
        draw_settings(m);
    } else {
        setting_set(b / 2, setting(b / 2) + (b & 1 ? 1 : -1));
        draw_value(m, b / 2);
    }
}

static void focus_on(menu_t *m, int b)
{
    const int was = m->focus;
    m->focus = b;
    if (was != b) redraw(m, was);
    redraw(m, b);
}

// The nearest button that way, or -1
static int neighbour(const menu_t *m, menu_key_t key)
{
    const rect_t f = rect_of(m, m->focus);
    int best = -1, best_far = 1 << 30;
    for (int b = 0; b < button_count(m); b++) {
        if (b == m->focus || !has(m, b)) continue;
        const rect_t r = rect_of(m, b);
        const int dx = r.x + r.w / 2 - f.x - f.w / 2, dy = r.y + r.h / 2 - f.y - f.h / 2;
        const bool across = key == MENU_KEY_LEFT || key == MENU_KEY_RIGHT;
        const int on = key == MENU_KEY_LEFT ? -dx : key == MENU_KEY_RIGHT ? dx : key == MENU_KEY_UP ? -dy : dy;
        const int aside = across ? dy : dx, far = on * 4 + (aside < 0 ? -aside : aside);
        if (on < 8 || (across && aside * aside > 18 * 18)) continue;        // sideways: only in the same row
        if (far < best_far) { best = b; best_far = far; }
    }
    return best;
}

static menu_action_t press(menu_t *m, int b)
{
    if (!has(m, b)) return MENU_NOTHING;
    if (m->view == MENU_BAR) return bar_tap(m, b);
    if (m->view == MENU_GAMES) return games_tap(m, b);
    page_tap(m, b);
    return MENU_NOTHING;
}

static void next_letter(menu_t *m)      // after the last one: from the start again
{
    int i = m->top + (m->focus < ROWS ? m->focus : 0);
    const char now = letter_of(m, i);
    while (i < m->files->count && letter_of(m, i) == now) i++;
    if (i >= m->files->count) i = 0;
    m->top = i < last_top(m) ? i : last_top(m);
    m->focus = i - m->top;
    draw_list(m);
}

// The list under real buttons: up and down go on past its edges, left and right are pages. false: not for the list
static bool list_key(menu_t *m, menu_key_t key)
{
    if (key == MENU_KEY_LETTER) { next_letter(m); return true; }
    if (m->focus >= ROWS) return false;
    const int step = key == MENU_KEY_LEFT ? -ROWS : key == MENU_KEY_RIGHT ? ROWS : key == MENU_KEY_UP && !m->focus ? -1 :
                     key == MENU_KEY_DOWN && m->focus == ROWS - 1 ? 1 : 0;
    if (!step) return false;
    if (key == MENU_KEY_UP && !m->top) return false;
    const int top = m->top;
    scroll_to(m, m->top + step);
    if (top == m->top && (key == MENU_KEY_LEFT || key == MENU_KEY_RIGHT))      // no more pages: to the end
        focus_on(m, key == MENU_KEY_LEFT ? 0 : (m->files->count < ROWS ? m->files->count : ROWS) - 1);
    return true;
}

menu_action_t menu_key(menu_t *m, menu_key_t key)
{
    if (m->touching) return MENU_NOTHING;
    m->keys = true;
    if (key == MENU_KEY_MENU || m->view == MENU_CLOSED) {
        const bool open = key == MENU_KEY_MENU && m->view == MENU_CLOSED;
        if (open) {
            m->sure = false;
            m->focus = 0;
            draw_bar(m);
        }
        m->view = open ? MENU_BAR : MENU_CLOSED;
        m->message = NULL;
        return MENU_NOTHING;
    }
    if (m->view == MENU_GAMES && m->message && m->files->count) {       // it has been read
        m->message = NULL;
        first_focus(m);
        draw_list(m);
        return MENU_NOTHING;
    }
    if (key == MENU_KEY_BACK) {
        if (m->view == MENU_GAMES && games_has(m, G_UP)) return press(m, G_UP);
        m->view = MENU_CLOSED;
        return MENU_NOTHING;
    }
    if (m->focus < 0) {                                     // it only shows itself
        focus_on(m, has(m, 0) ? 0 : G_CLOSE);
        return MENU_NOTHING;
    }
    if (key == MENU_KEY_OK) return press(m, m->focus);
    if (m->view == MENU_GAMES && m->files->count && list_key(m, key)) return MENU_NOTHING;
    if (key == MENU_KEY_LETTER) return MENU_NOTHING;
    if (m->view == MENU_SETTINGS && m->focus < CLOSE && (key == MENU_KEY_LEFT || key == MENU_KEY_RIGHT)) {     // changes the value in this row
        focus_on(m, (m->focus & ~1) + (key == MENU_KEY_RIGHT));
        return press(m, m->focus);
    }
    const int b = neighbour(m, key);
    if (b >= 0) {
        if (m->view == MENU_BAR && m->sure) {
            m->sure = false;
            draw_bar_button(m, RESET);
        }
        focus_on(m, b);
    }
    return MENU_NOTHING;
}

static void strip_to(menu_t *m, int y)
{
    const int at = y - STRIP.y - 24, room = STRIP.h - 48, last = last_top(m);
    const int top = at < 0 ? 0 : at > room ? last : at * last / room;
    if (top != m->top) scroll_to(m, top);
    else draw_strip(m);
}

menu_action_t menu_update(menu_t *m, const touch_point_t *points, int n)
{
    if (n > 0 && !m->touching) {                    // a finger goes down
        const int x = points[0].x, y = points[0].y;
        m->touching = true;
        m->keys = false;
        m->drag = DRAG_NOTHING;
        focus_on(m, -1);
        if (m->view == MENU_GAMES && m->message && m->files->count) {       // it has been read
            m->message = NULL;
            draw_list(m);
            return MENU_NOTHING;
        }
        m->down = button_at(m, x, y);
        m->inside = m->down >= 0;
        if (m->view == MENU_CLOSED) {
            m->view = MENU_BAR;
            m->sure = false;
            draw_bar(m);
        } else if (m->view == MENU_BAR && y >= MENU_BAR_H) {
            m->view = MENU_CLOSED;
        } else if (m->view == MENU_GAMES && y >= HEAD_H && x >= STRIP.x - 6 && last_top(m)) {
            m->down = -1;
            m->inside = false;
            m->drag = DRAG_STRIP;
            strip_to(m, y);
        } else {
            m->drag_y = y;
            m->drag_top = m->top;
            redraw(m, m->down);
        }
    } else if (n > 0 && m->drag == DRAG_STRIP) {
        strip_to(m, points[0].y);
    } else if (n > 0 && m->drag == DRAG_LIST) {
        const int up = m->drag_y - points[0].y;
        scroll_to(m, m->drag_top + (up + (up < 0 ? -ROW_H : ROW_H) / 2) / ROW_H);
    } else if (n > 0 && m->down >= 0) {             // it moves
        const int far = points[0].y - m->drag_y;
        if (m->view == MENU_GAMES && m->down < ROWS && far * far > 14 * 14 && last_top(m)) {    // not a tap: it pulls the list
            const int was = m->down;
            m->drag = DRAG_LIST;
            m->down = -1;
            m->inside = false;
            redraw(m, was);
            return MENU_NOTHING;
        }
        const bool inside = button_at(m, points[0].x, points[0].y) == m->down;
        if (inside != m->inside) {
            m->inside = inside;
            redraw(m, m->down);
        }
    } else if (n == 0 && m->touching) {             // it is lifted
        const int b = m->inside ? m->down : -1, was = m->down, drag = m->drag;
        m->touching = m->inside = false;
        m->down = -1;
        m->drag = DRAG_NOTHING;
        if (drag == DRAG_STRIP) draw_strip(m);
        redraw(m, was);
        if (b >= 0) return press(m, b);
    }
    return MENU_NOTHING;
}

void menu_battery(menu_t *m, int percent, bool charging)
{
    if (percent == m->battery && charging == m->charging) return;
    m->battery = percent;
    m->charging = charging;
    draw_battery(m);
}

void menu_init(menu_t *m, uint16_t *bar, uint16_t *page, files_t *files)
{
    *m = (menu_t){ .bar = { .px = bar, .w = MENU_W, .h = MENU_BAR_H }, .page = { .px = page, .w = MENU_W, .h = MENU_PAGE_H }, .down = -1, .focus = -1, .battery = -2, .files = files };
    draw_bar(m);
    draw_settings(m);
}
