#include "ui.h"
#include "audio.h"
#include "battery.h"
#include "buttons.h"
#include "controls.h"
#include "display.h"
#include "machine.h"
#include "menu.h"
#include "nes.h"
#include "settings.h"
#include "storage.h"
#include "touch.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "driver/ppa.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POLL_MS         5
#define SETTINGS_FILE   STORAGE_ROOT "/nes-touch3.cfg"
#define GAMES_FOLDER    STORAGE_ROOT "/games"
#define GAME_LIMIT      (8 << 20)
#define ALIGN           128                     // of pictures for the PPA: a cache line
#define ROUND(n)        (((n) + ALIGN - 1) & ~(ALIGN - 1))
#define PICTURE_X       112                     // pixel for pixel, in the middle
#define EDGE            8                       // lines at the top and bottom that a television hid. Games leave rubbish there
#define PICTURE_Y       (40 + EDGE)
#define READOUT_W       240
#define READOUT_H       24
#define PIECE           12000                   // pixels, 2.4 ms: what may be sent beside a game's picture, 60 times a second

// The setting "Picture": where it is, and which of its lines are seen. The PPA enlarges by 16ths. All but the first only
// without controls beside them, and 30 times a second
typedef struct { int x, y, w, h, from, lines, across, down; } shape_t;
static const shape_t shapes[] = {
    { PICTURE_X, PICTURE_Y, NES_W, NES_H - 2 * EDGE, EDGE, NES_H - 2 * EDGE, 16, 16 },      // Sharp
    { 40, 6, 400, 308, EDGE, NES_H - 2 * EDGE, 25, 22 },            // Large: all that a television showed, as wide as there
    { 24, 0, 432, 319, 9, 222, 27, 23 },                            // Zoom: the same shape
    { 0, 0, 480, 319, 9, 222, 30, 23 },                             // Full: a little too wide
};

extern const uint8_t font_bin[] asm("_binary_font_bin_start"), logo_bin[] asm("_binary_logo_bin_start");

static const char *TAG = "ui";
static menu_t menu;
static gfx_t panels[2], readout;
static uint16_t *large_px, *last_picture;
static ppa_client_handle_t ppa;
static volatile bool controls_shown, resend, off_wanted;
static uint16_t *volatile lcd_wanted;
static uint16_t *volatile picture_wanted;
static touch_point_t tap;
static volatile int tap_polls, press_polls;
static volatile uint32_t press_buttons;
static const char *volatile wanted;             // from ui_load, and what came of it
static const char *volatile wanted_problem;
static volatile bool close_menu;
static bool real_pad;                           // played with real buttons: no controls beside the picture
static unsigned saved;                          // settings_changes() when the settings were as on the card

// ---- Showing. Its own task: the picture when there is a new one, and what has been drawn in the others

typedef struct { gfx_t *g; int x, y; rect_t todo; } layer_t;

static rect_t whole(const gfx_t *g) { return (rect_t){ 0, 0, g->w, g->h }; }

// Send what is dirty in a layer, at most so many pixels, not above the view's line top. Returns how many
static int send_layer(layer_t *l, int most, int top)
{
    rect_t *t = &l->todo;
    if (!t->w) *t = gfx_take_dirty(l->g);
    if (!t->w) return 0;
    rect_t r = *t;
    if (l->y + r.y < top) {
        r.h -= top - l->y - r.y;
        r.y = top - l->y;
    }
    if (r.h <= 0) {
        t->w = 0;
        return 0;
    }
    const int w = most / r.h > 1 ? most / r.h : 1;
    if (r.w > w) r.w = w;
    display_picture(l->g->px + r.y * l->g->w + r.x, l->g->w, l->x + r.x, l->y + r.y, r.w, r.h);
    t->x += r.w;
    t->w -= r.w;
    return r.w * r.h;
}

static int shape_now(void) { return controls_shown ? 0 : setting(SET_PICTURE); }

static void send_picture(const uint16_t *px, const shape_t *p, int top)
{
    const int cut = top > p->y ? top - p->y : 0;
    if (p == shapes) {
        display_picture(px + (p->from + cut) * NES_W, NES_W, p->x, p->y + cut, p->w, p->h - cut);
        return;
    }
    const ppa_srm_oper_config_t op = {
        .in = { .buffer = px, .pic_w = NES_W, .pic_h = NES_H, .block_w = NES_W, .block_h = p->lines, .block_offset_y = p->from,
                .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .out = { .buffer = large_px, .buffer_size = ROUND(VIEW_W * VIEW_H * 2), .pic_w = VIEW_W, .pic_h = VIEW_H, .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .scale_x = p->across / 16.0f, .scale_y = p->down / 16.0f, .mode = PPA_TRANS_MODE_BLOCKING,
    };
    if (ppa_do_scale_rotate_mirror(ppa, &op) != ESP_OK) return;
    display_picture(large_px + cut * VIEW_W, VIEW_W, p->x, p->y + cut, p->w, p->h - cut);
}

// A picture pixel for pixel takes 12.3 ms. Begun 0 to 12 ms after the refresh has come by, it does not tear: the game is made
// to come in the middle of that. The large ones take 24 to 31, half as fast as the refresh: they have to begin soon behind it,
// every second time, and are done before it catches up from behind
static const uint16_t *in_step(const uint16_t *px, const shape_t *p)
{
    const int period = display_period(), edge = p->x + p->w - 1;
    int since = display_since(edge);
    if (p == shapes) {
        int late = since - 5000;
        if (late > period / 2) late -= period;
        machine_in_step(late);
        return px;
    }
    const int room = period - p->w * 32 - 300;
    if (since < room) return px;
    if (period - since > 2000) vTaskDelay(pdMS_TO_TICKS((period - since) / 1000 - 1));
    for (int i = 0; i < 60 && display_since(edge) >= room; i++) { }
    bool newer;
    return machine_picture(0, &newer);
}

static void show_task(void *arg)
{
    layer_t page = { .g = &menu.page }, bar = { .g = &menu.bar }, speed = { .g = &readout, .x = (VIEW_W - READOUT_W) / 2, .y = VIEW_H - READOUT_H };
    layer_t sides[2] = { { .g = &panels[0] }, { .g = &panels[1], .x = PANEL_RIGHT_X } };
    layer_t *const all[] = { &page, &bar, &speed, &sides[0], &sides[1] };
    int was = -1;
    uint16_t *copying = NULL;
    for (;;) {
        bool new;
        const uint16_t *px = machine_picture(10, &new);
        const menu_view_t view = menu.view;
        static bool pal;
        if (pal != machine_pal()) display_set_pal(pal = machine_pal());
        const bool with_page = view > MENU_BAR, beside = controls_shown, with_speed = setting(SET_SPEED);
        const int which = with_page || beside ? 0 : shape_now();
        const shape_t *p = &shapes[which];
        if (picture_wanted) {
            memcpy(picture_wanted, px, NES_W * NES_H * 2);
            picture_wanted = NULL;
        }
        if (lcd_wanted && !copying) {           // a copy of everything: so everything has to be sent
            display_copy_to(copying = lcd_wanted);
            was = -1;
        }
        const int now = with_page | (view == MENU_BAR) << 1 | beside << 2 | with_speed << 3 | which << 4;
        const bool all_new = now != was || resend;
        if (all_new) {                          // something else is where: send all of it, black where there is nothing
            was = now;
            resend = false;
            for (int i = 0; i < 5; i++) {
                all[i]->todo.w = 0;
                gfx_dirty(all[i]->g, whole(all[i]->g));
            }
            new = true;
        }
        const int top = view == MENU_BAR ? MENU_BAR_H : 0;
        if (with_page) {
            while (send_layer(&page, VIEW_W * VIEW_H, 0)) { }
        } else {
            if (top) while (send_layer(&bar, VIEW_W * VIEW_H, 0)) { }
            if (new) px = in_step(px, p);
            if (new) send_picture(px, p, top);
            if (all_new) {
                display_black(p->x, top, p->w, p->y - top);
                display_black(p->x, p->y + p->h, p->w, VIEW_H - p->y - p->h);
                if (!beside) {
                    display_black(0, top, p->x, VIEW_H - top);
                    display_black(p->x + p->w, top, VIEW_W - p->x - p->w, VIEW_H - top);
                }
            }
            int left = all_new ? VIEW_W * VIEW_H : PIECE;
            for (int i = 0; beside && i < 2; i++) left -= send_layer(&sides[i], left > 0 ? left : 1, top);
            if (new && which) gfx_dirty(speed.g, whole(speed.g));       // the picture has gone over it
            if (with_speed) while (send_layer(&speed, VIEW_W * VIEW_H, top)) { }
        }
        if (copying) {
            display_copy_to(NULL);
            copying = NULL;
            lcd_wanted = NULL;
        }
    }
}

const uint16_t *ui_picture(void)
{
    picture_wanted = last_picture;
    while (picture_wanted) vTaskDelay(1);
    return last_picture;
}

void ui_read_lcd(uint16_t *view)
{
    lcd_wanted = view;
    while (lcd_wanted) vTaskDelay(1);
}

static void draw_controls(uint32_t buttons, bool all)
{
    static uint32_t drawn;
    const uint32_t changed = all ? ~0u : drawn ^ buttons;
    if (!changed) return;
    for (int i = 0; i < 2; i++) controls_draw(&panels[i], i, buttons, changed);
    drawn = buttons;
}

// ---- Settings and the card

static void use_settings(void)
{
    static const uint8_t light[4] = { 15, 40, 70, 100 };
    static int volume = -1, brightness = -1, turned = 0;
    if (volume != setting(SET_VOLUME)) audio_set_volume(volume = setting(SET_VOLUME));
    if (brightness != setting(SET_BRIGHTNESS)) display_backlight(light[brightness = setting(SET_BRIGHTNESS)]);
    if (turned != setting(SET_TURNED)) {
        turned = setting(SET_TURNED);
        display_turn(turned);
        touch_turn(turned);
        resend = true;
    }
    controls_shown = setting(SET_CONTROLS) && !real_pad;
}

static const char *check_card(void)
{
    bool fresh;
    const char *problem = storage_ready(&fresh);
    if (fresh) {
        settings_load(SETTINGS_FILE);
        use_settings();
        saved = settings_changes();
    }
    menu.no_card = problem;
    return problem;
}

static void save_settings(void)
{
    if (saved == settings_changes()) return;
    if (settings_save(SETTINGS_FILE)) saved = settings_changes();
    else ESP_LOGW(TAG, "settings not saved");
}

static const char *load(const char *path)
{
    const int64_t start = esp_timer_get_time();
    const int f = open(path, O_RDONLY);
    if (f < 0) return "Cannot read that file";
    struct stat st;
    const char *problem = "Cannot read that file";
    uint8_t *file = NULL;
    if (fstat(f, &st) == 0 && st.st_size > GAME_LIMIT) {
        problem = "That file is too big";
    } else if ((file = heap_caps_aligned_alloc(ALIGN, st.st_size + 4, MALLOC_CAP_SPIRAM)) && read(f, file, st.st_size) == st.st_size) {
        char save[300];
        const char *dot = strrchr(path, '.');
        const int n = snprintf(save, sizeof save, "%.*s.sav", dot ? (int)(dot - path) : (int)strlen(path), path);
        problem = machine_insert(file, st.st_size, strrchr(path, '/') + 1, n < (int)sizeof save ? save : "");
        file = NULL;                            // it is not ours any more
    }
    free(file);
    close(f);
    ESP_LOGI(TAG, "%s: %s, %d ms", path, problem ? problem : "loaded", (int)((esp_timer_get_time() - start) / 1000));
    return problem;
}

const char *ui_load(const char *path)
{
    wanted = path;
    while (wanted) vTaskDelay(1);
    return wanted_problem;
}

static void load_chosen(void)
{
    char path[512];
    const char *problem = "That name is too long";
    if (menu_path(&menu, path, sizeof path)) problem = load(path);
    menu_loaded(&menu, problem);
}

static void now_and_then(void)          // every second
{
    static int polls;
    if (polls++ % (1000 / POLL_MS)) return;
    if (setting(SET_SPEED)) {
        gfx_fill(&readout, whole(&readout), 0);
        gfx_text(&readout, whole(&readout), FONT_SMALL, ALIGN_CENTRE, 0xffffff, machine_speed());
    }
    bool charging;
    const int percent = battery_read(&charging);
    if (percent != -2) menu_battery(&menu, percent, charging);      // no answer: what it was
}

// ---- The task

static void act(menu_action_t action)       // what the menu wants done
{
    if (action == MENU_RESET) machine_reset();
    if (action == MENU_OPEN_GAMES) menu_games(&menu, STORAGE_ROOT, GAMES_FOLDER, check_card());
    if (action == MENU_LOAD) load_chosen();
    if (menu.view == MENU_CLOSED) save_settings();
    machine_pause(menu_pauses(&menu));
}

// Real buttons go to the menu while it is open, else to the game. Returns those for the game
static uint32_t use_buttons(uint32_t down)
{
    static const struct { uint32_t bits; menu_key_t key; } keys[] = {
        { BUTTON_MENU, MENU_KEY_MENU }, { PAD_UP, MENU_KEY_UP }, { PAD_DOWN, MENU_KEY_DOWN }, { PAD_LEFT, MENU_KEY_LEFT },
        { PAD_RIGHT, MENU_KEY_RIGHT }, { PAD_A | PAD_START, MENU_KEY_OK }, { PAD_B, MENU_KEY_BACK }, { PAD_SELECT, MENU_KEY_LETTER },
    };
    static const uint32_t cross = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT;
    static uint32_t before, kept;           // kept from the game until let go: they were for the menu
    static int held;
    uint32_t fresh = down & ~before;
    held = down & cross && down == before ? held + 1 : 0;
    before = down;
    if (held == 400 / POLL_MS) {            // the cross repeats
        fresh = down & cross;
        held -= 90 / POLL_MS;
    }
    if (fresh && !real_pad) {
        real_pad = true;
        controls_shown = false;
    }
    if (menu.view != MENU_CLOSED || fresh & BUTTON_MENU) {
        kept |= down;
        for (int i = 0; i < (int)(sizeof keys / sizeof *keys); i++)
            if (fresh & keys[i].bits) {
                act(menu_key(&menu, keys[i].key));
                break;
            }
    }
    kept &= down;
    return down & ~kept & ~BUTTON_MENU;
}

// A finger on the picture as a light gun. false: beside the picture
static bool aim(const touch_point_t *p)
{
    const int which = shape_now();
    const shape_t *q = &shapes[which];
    const int x = (p->x - q->x) * 16 / q->across, y = (p->y - q->y) * 16 / q->down + q->from;
    if (p->x < q->x || x >= NES_W || p->y < (which ? 24 : q->y) || y >= q->from + q->lines) return false;     // the top is for the menu
    machine_set_gun(true, true, x, y);
    return true;
}

static void switch_off(void)
{
    ESP_LOGI(TAG, "switching off");
    machine_pause(true);
    display_backlight(0);
    vTaskDelay(pdMS_TO_TICKS(50));      // the frame it was in
    machine_save();
    save_settings();
    while (battery_key()) vTaskDelay(pdMS_TO_TICKS(POLL_MS));   // still held, it might switch on again
    vTaskDelay(pdMS_TO_TICKS(50));
    battery_off();
    ESP_LOGW(TAG, "still on");          // then stay dark until PWR is pressed, and start afresh
    while (!battery_key()) vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    esp_restart();
}

static void watch_power_key(void)       // held for 1.5 seconds: off
{
    static int held = -1;               // -1: not up yet since the start, which it may have caused
    if (!battery_key()) held = 0;
    else if (held >= 0) held++;
    if (held >= 1500 / POLL_MS || off_wanted) switch_off();
}

static void ui_task(void *arg)
{
    enum { NOBODY, TO_MENU, TO_PAD, TO_GUN } touch = NOBODY;    // who has the fingers, until all are up
    unsigned changes = settings_changes();
    uint32_t buttons = 0;
    int save_polls = 0;
    for (;;) {
        touch_point_t points[TOUCH_MAX];
        int n = touch_read(points);
        if (tap_polls > 0) {
            points[0] = tap;
            n = --tap_polls ? 1 : 0;
        }
        const bool gun = setting(SET_GUN);
        if (n > 0 && touch == NOBODY) {
            ESP_LOGD(TAG, "touch at %d, %d", points[0].x, points[0].y);
            const bool closed = menu.view == MENU_CLOSED;
            if (closed && controls_shown && controls_want(&points[0])) touch = TO_PAD;
            else if (closed && gun && aim(&points[0])) touch = TO_GUN;
            else touch = TO_MENU;
            if (real_pad && touch == TO_MENU) {     // the controls come back
                real_pad = false;
                controls_shown = setting(SET_CONTROLS);
            }
        }
        if (n >= 0 && touch == TO_PAD) {
            buttons = controls_buttons(points, n);
            draw_controls(buttons, false);
        } else if (n >= 0 && touch == TO_MENU) {
            act(menu_update(&menu, points, n));
        } else if (n > 0 && touch == TO_GUN) {
            aim(&points[0]);
        }
        if (n == 0) {
            touch = NOBODY;
            machine_set_gun(gun, false, -1, -1);
        }
        uint32_t from_pc = 0;
        if (press_polls > 0) { press_polls--; from_pc = press_buttons; }
        machine_set_pad(buttons | use_buttons(buttons_read() | from_pc));
        if (wanted) {
            wanted_problem = files_kind_of(wanted) == FILE_GAME ? load(wanted) : "not a game";
            close_menu |= !wanted_problem;
            wanted = NULL;
        }
        if (close_menu) {
            close_menu = false;
            menu.view = MENU_CLOSED;
            machine_pause(false);
        }
        if (changes != settings_changes()) {
            changes = settings_changes();
            use_settings();
        }
        if (++save_polls == 3000 / POLL_MS) {
            save_polls = 0;
            machine_save();
        }
        watch_power_key();
        now_and_then();
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void ui_close_menu(void) { close_menu = true; }
void ui_switch_off(void) { off_wanted = true; }

void ui_tap(int x, int y, int ms)
{
    tap = (touch_point_t){ .id = 0, .x = x, .y = y };
    tap_polls = ms / POLL_MS + 1;
}

void ui_press(uint32_t b, int ms)
{
    press_buttons = b;
    press_polls = ms / POLL_MS + 1;
}

static uint16_t *psram(size_t pixels) { return heap_caps_aligned_calloc(ALIGN, 1, ROUND(pixels * 2), MALLOC_CAP_SPIRAM); }

esp_err_t ui_init(i2c_master_bus_handle_t bus)
{
    settings_defaults();
    buttons_init();
    gfx_init(font_bin, logo_bin);
    if (touch_init(bus) != ESP_OK) ESP_LOGE(TAG, "no touch");
    uint16_t *bar = psram(MENU_W * MENU_BAR_H), *page = psram(MENU_W * MENU_PAGE_H);
    files_t *files = heap_caps_calloc(1, sizeof *files, MALLOC_CAP_SPIRAM);
    for (int i = 0; i < 2; i++) panels[i] = (gfx_t){ .px = psram(PANEL_W * PANEL_H), .w = PANEL_W, .h = PANEL_H };
    readout = (gfx_t){ .px = psram(READOUT_W * READOUT_H), .w = READOUT_W, .h = READOUT_H };
    large_px = psram(VIEW_W * VIEW_H);
    last_picture = psram(NES_W * NES_H);
    ESP_RETURN_ON_FALSE(bar && page && files && panels[0].px && panels[1].px && readout.px && large_px && last_picture, ESP_ERR_NO_MEM, TAG, "no PSRAM");
    const ppa_client_config_t srm = { .oper_type = PPA_OPERATION_SRM };
    ESP_RETURN_ON_ERROR(ppa_register_client(&srm, &ppa), TAG, "PPA");
    menu_init(&menu, bar, page, files);
    draw_controls(0, true);
    use_settings();
    return ESP_OK;
}

void ui_start(void)
{
    // Nothing to play yet: begin with the list of games
    menu_games(&menu, STORAGE_ROOT, GAMES_FOLDER, check_card());
    machine_pause(true);
    // The show task mostly waits for the LCD. It has to begin with a new picture at once
    xTaskCreatePinnedToCore(show_task, "show", 4096, NULL, 7, NULL, 0);
    xTaskCreatePinnedToCore(ui_task, "ui", 8192, NULL, 4, NULL, 0);
}
