// Tests the menu and the touch controls (main/menu.c, controls.c, gfx.c, settings.c, files.c) on the PC, and saves pictures of them as .ppm
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "controls.h"
#include "menu.h"
#include "nes.h"
#include "settings.h"

static menu_t m;
static uint16_t bar[MENU_W * MENU_BAR_H], page[MENU_W * MENU_PAGE_H], panels[2][PANEL_W * PANEL_H], view[480 * 320];
static int count, failed;

static void check(const char *what, int got, int want)
{
    count++;
    if (got == want) return;
    failed++;
    printf("  %s: %d not %d\n", what, got, want);
}

static void save_px(const char *name, const uint16_t *px, int w, int h)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        int c = px[i];
        fputc((c >> 11) * 255 / 31, f);
        fputc((c >> 5 & 63) * 255 / 63, f);
        fputc((c & 31) * 255 / 31, f);
    }
    fclose(f);
}

static void save(const char *name) { save_px(name, m.page.px, MENU_W, MENU_PAGE_H); }

static void put(const uint16_t *px, int w, int h, int x, int y)
{
    for (int i = 0; i < h; i++) memcpy(view + (y + i) * 480 + x, px + i * w, w * 2);
}

// The whole LCD as ui.c makes it: panels, a game's picture (picture.raw, if there is one), the bar
static void save_view(const char *name, uint32_t buttons, bool with_bar)
{
    static uint16_t game[256 * 240];
    FILE *f = fopen("picture.raw", "rb");
    if (f) {
        if (!fread(game, 1, sizeof game, f)) printf("  no picture\n");
        fclose(f);
    }
    memset(view, 0, sizeof view);
    for (int i = 0; i < 2; i++) {
        gfx_t g = { .px = panels[i], .w = PANEL_W, .h = PANEL_H };
        controls_draw(&g, i, buttons, ~0u);
        put(panels[i], PANEL_W, PANEL_H, i * PANEL_RIGHT_X, 0);
    }
    put(game, 256, 240, 112, 40);
    if (with_bar) put(bar, MENU_W, MENU_BAR_H, 0, 0);
    save_px(name, view, 480, 320);
}

static void down(int x, int y) { menu_update(&m, &(touch_point_t){ 0, x, y }, 1); }
static menu_action_t up(void) { return menu_update(&m, NULL, 0); }
static menu_action_t tap(int x, int y) { down(x, y); return up(); }
static uint32_t pad(int x, int y) { return controls_buttons(&(touch_point_t){ 0, x, y }, 1); }

#define BAR_X(b)    (6 + (b) * 91 + 42)
#define LESS_X      260
#define MORE_X      445
#define ROW_Y(r)    (44 + (r) * 39 + 17)
#define DONE_X      328
#define SECOND_X    245         // Defaults, or Up

int main(int argc, char **argv)
{
    static _Alignas(4) uint8_t font[200000], logo[LOGO_W * LOGO_H * 3];
    if (argc < 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f || !fread(font, 1, sizeof font, f)) return 2;
    fclose(f);
    f = fopen(argv[2], "rb");
    if (!f || fread(logo, 1, sizeof logo, f) != sizeof logo) return 2;
    fclose(f);
    gfx_init(font, logo);
    settings_defaults();
    static files_t files;
    menu_init(&m, bar, page, &files);

    // ---- What has to be sent to the LCD
    static uint16_t px[100 * 50];
    gfx_t g = { .px = px, .w = 100, .h = 50 };
    check("nothing dirty", gfx_take_dirty(&g).w, 0);
    gfx_fill(&g, (rect_t){ 10, 5, 20, 10 }, 0);
    gfx_fill(&g, (rect_t){ 90, 40, 20, 20 }, 0);
    rect_t d = gfx_take_dirty(&g);
    check("dirty: both, inside the picture", d.x == 10 && d.y == 5 && d.w == 90 && d.h == 45, 1);
    check("then clean", gfx_take_dirty(&g).w, 0);

    // ---- The bar
    check("closed at first", m.view, MENU_CLOSED);
    tap(240, 200);
    check("a tap opens the bar", m.view, MENU_BAR);
    check("the game goes on", menu_pauses(&m), 0);
    tap(240, 200);
    check("a tap on the picture closes it", m.view, MENU_CLOSED);
    tap(BAR_X(1), 30);
    check("where the buttons will be: only opens it", m.view, MENU_BAR);
    static const struct { int percent; bool charging; const char *name; } powers[] = {
        { -1, false, "power_usb.ppm" }, { 100, false, "power_full.ppm" }, { 59, true, "power_charging.ppm" },
        { 25, false, "power_amber.ppm" }, { 8, false, "power_red.ppm" }, { 5, true, "power_red_charging.ppm" },
    };
    for (unsigned i = 0; i < sizeof powers / sizeof *powers; i++) {
        menu_battery(&m, powers[i].percent, powers[i].charging);
        save_view(powers[i].name, 0, true);
    }
    menu_battery(&m, 87, true);
    save_view("bar.ppm", 0, true);
    tap(BAR_X(1), 30);
    check("Controls off", !setting(SET_CONTROLS) && m.view == MENU_CLOSED, 1);
    tap(240, 200);
    tap(BAR_X(1), 30);
    check("Controls on", setting(SET_CONTROLS), 1);
    tap(240, 200);
    down(BAR_X(1), 30);
    save_view("bar_pressed.ppm", PAD_A, true);
    down(240, 200);
    check("sliding off a button cancels it", up(), MENU_NOTHING);
    check("and leaves the bar", m.view, MENU_BAR);
    check("Reset asks", tap(BAR_X(3), 30), MENU_NOTHING);
    save_view("bar_sure.ppm", PAD_LEFT | PAD_DOWN, true);
    check("then resets", tap(BAR_X(3), 30), MENU_RESET);
    tap(240, 200);
    tap(BAR_X(3), 30);
    tap(240, 200);
    tap(240, 200);
    check("closing it forgets the question", tap(BAR_X(3), 30), MENU_NOTHING);

    // ---- The Settings page
    tap(BAR_X(2), 30);
    check("Settings", m.view, MENU_SETTINGS);
    check("the game waits", menu_pauses(&m), 1);
    save("settings.ppm");
    tap(MORE_X, ROW_Y(0));
    check("volume up", setting(SET_VOLUME), 8);
    for (int i = 0; i < 20; i++) tap(MORE_X, ROW_Y(0));
    check("up to 10", setting(SET_VOLUME), 10);
    for (int i = 0; i < 20; i++) tap(LESS_X, ROW_Y(0));
    check("down to 0", setting(SET_VOLUME), 0);
    for (int s = 0; s < SETTINGS_SHOWN; s++) {
        for (int i = 0; i < 12; i++) tap(MORE_X, ROW_Y(s));
        check(settings_info[s].name, setting(s), settings_info[s].count - 1);
    }
    down(LESS_X, ROW_Y(2));
    save("settings_changed.ppm");
    up();
    tap(SECOND_X, 20);
    for (int s = 0; s < SETTINGS_SHOWN; s++) check("Defaults", setting(s), settings_info[s].normal);
    tap(DONE_X, 20);
    check("Done", m.view, MENU_CLOSED);

    // ---- The settings file
    setting_set(SET_VOLUME, 3);
    setting_set(SET_REGION, 2);
    check("save", settings_save("test.cfg"), 1);
    settings_defaults();
    check("load", settings_load("test.cfg"), 1);
    check("volume from the file", setting(SET_VOLUME), 3);
    check("region from the file", setting(SET_REGION), 2);
    f = fopen("test.cfg", "w");
    fputs("rubbish\n=\nvolume=\nregion=99\nnew=1\r\nspeed = 1\r\n", f);
    fclose(f);
    settings_load("test.cfg");
    check("no number: stays", setting(SET_VOLUME), 3);
    check("too much: the last choice", setting(SET_REGION), 2);
    check("spaces and CR LF", setting(SET_SPEED), 1);
    check("no file", settings_load("none.cfg"), 0);

    // ---- The Games page. On the card: a folder with 2 folders and 60 games
    char path[300];
    tap(240, 200);
    check("Games", tap(BAR_X(0), 30), MENU_OPEN_GAMES);
    menu_games(&m, "card", "card/games", "No SD card");
    check("no card: the page opens", m.view, MENU_GAMES);
    save("games_no_card.ppm");
    tap(DONE_X, 20);
    check("and closes", m.view, MENU_CLOSED);
    menu_games(&m, "card", "card/games", NULL);
    check("folders and files", files.count, 62);
    check("folders first", !strcmp(files.name[0], "0 FAV") && files_kind(&files, 0) == FILE_FOLDER, 1);
    save("games.ppm");
    down(200, ROW_Y(5));
    down(200, ROW_Y(4));
    for (int y = ROW_Y(4); y > ROW_Y(1); y -= 5) down(200, y);
    down(200, ROW_Y(1));
    check("lifting after a drag chooses nothing", up(), MENU_NOTHING);
    check("the list was pulled up", m.top, 4);
    down(460, 310);
    check("the strip goes to the end", m.top, 62 - 7);
    down(460, 180);
    save("games_strip.ppm");
    check("and to the middle", m.top > 20 && m.top < 35, 1);
    down(460, 50);
    up();
    check("and back", m.top, 0);
    tap(460, 310);
    check("a file at the end", tap(200, ROW_Y(6)), MENU_LOAD);
    check("its path", menu_path(&m, path, sizeof path) && !strcmp(path, "card/games/T Game 9 with quite a long name (Europe) (Rev A).nes"), 1);
    menu_loaded(&m, "Its cartridge type is not known: 163");
    check("not loaded: the page stays", m.view, MENU_GAMES);
    save("games_problem.ppm");
    check("a tap only puts the message away", tap(200, ROW_Y(6)) == MENU_NOTHING && !m.message, 1);
    check("the next one is for the list", tap(200, ROW_Y(6)), MENU_LOAD);
    menu_loaded(&m, NULL);
    check("loaded: it closes", m.view, MENU_CLOSED);
    menu_games(&m, "card", "card/games", NULL);
    check("opens where it was", m.top, 55);
    tap(460, 50);
    tap(200, ROW_Y(0));
    check("into a folder: only what we know", files.count, 2);
    check("sorted, capitals or not", !strcmp(files.name[0], "ARKANOID.NES") && !strcmp(files.name[1], "bubble.nes"), 1);
    save("games_folder.ppm");
    tap(SECOND_X, 20);
    check("Up", !strcmp(m.folder, "card/games"), 1);
    tap(200, ROW_Y(1));
    check("an empty folder", files.count, 0);
    save("games_empty.ppm");
    tap(SECOND_X, 20);
    tap(SECOND_X, 20);
    check("Up to the card itself", !strcmp(m.folder, "card") && files.count == 1, 1);
    tap(SECOND_X, 20);
    check("and no further", strcmp(m.folder, "card"), 0);
    tap(DONE_X, 20);
    m.folder[0] = 0;
    menu_games(&m, "card", "card/nothing", NULL);
    check("no games folder: the card itself", !strcmp(m.folder, "card") && files.count == 1, 1);
    menu_games(&m, "gone", "gone/games", NULL);
    check("a card that cannot be read", m.message && !files.count, 1);
    tap(DONE_X, 20);

    // ---- With real buttons
    m.folder[0] = 0;
    menu_key(&m, MENU_KEY_MENU);
    check("Menu opens the bar", m.view == MENU_BAR && m.focus == 0, 1);
    save_view("bar_keys.ppm", 0, true);
    menu_key(&m, MENU_KEY_RIGHT);
    menu_key(&m, MENU_KEY_RIGHT);
    menu_key(&m, MENU_KEY_RIGHT);
    menu_key(&m, MENU_KEY_RIGHT);
    check("the last button", m.focus, 3);
    menu_key(&m, MENU_KEY_OK);
    menu_key(&m, MENU_KEY_LEFT);
    check("moving on forgets the question", m.sure, 0);
    menu_key(&m, MENU_KEY_OK);
    check("Settings", m.view, MENU_SETTINGS);
    const int volume = setting(SET_VOLUME);
    menu_key(&m, MENU_KEY_RIGHT);
    check("right: louder", setting(SET_VOLUME), volume + 1);
    menu_key(&m, MENU_KEY_LEFT);
    menu_key(&m, MENU_KEY_LEFT);
    check("left: quieter", setting(SET_VOLUME), volume - 1);
    menu_key(&m, MENU_KEY_DOWN);
    check("down: the next row", m.focus / 2, 1);
    save("settings_keys.ppm");
    menu_key(&m, MENU_KEY_UP);
    menu_key(&m, MENU_KEY_UP);
    check("up: the buttons above", m.focus >= 2 * SETTINGS_SHOWN, 1);
    menu_key(&m, MENU_KEY_BACK);
    check("B closes", m.view, MENU_CLOSED);
    menu_games(&m, "card", "card/games", NULL);
    check("begins on the first", m.focus, 0);
    for (int i = 0; i < 8; i++) menu_key(&m, MENU_KEY_DOWN);
    check("down past the edge", m.top == 2 && m.focus == 6, 1);
    menu_key(&m, MENU_KEY_RIGHT);
    check("a page on", m.top, 9);
    save("games_keys.ppm");
    menu_key(&m, MENU_KEY_LETTER);
    check("Select: the next letter", files.name[m.top + m.focus][0], 'F');
    for (int i = 0; i < 14; i++) menu_key(&m, MENU_KEY_LETTER);
    check("the last letter", files.name[m.top + m.focus][0], 'T');
    menu_key(&m, MENU_KEY_LETTER);
    check("then the first file", m.top + m.focus, 0);
    menu_key(&m, MENU_KEY_UP);
    check("up from it: Close or Up", m.focus >= 7, 1);
    menu_key(&m, MENU_KEY_DOWN);
    check("A: into the folder", menu_key(&m, MENU_KEY_OK) == MENU_NOTHING && files.count == 2, 1);
    menu_key(&m, MENU_KEY_DOWN);
    menu_key(&m, MENU_KEY_DOWN);
    check("a short list ends", m.focus, 1);
    check("A: load", menu_key(&m, MENU_KEY_OK) == MENU_LOAD && !strcmp(files.name[m.chosen], "bubble.nes"), 1);
    menu_loaded(&m, "That is not a NES game");
    menu_key(&m, MENU_KEY_OK);
    check("A only puts the message away", m.message == NULL && m.view == MENU_GAMES, 1);
    menu_key(&m, MENU_KEY_BACK);
    check("B: the folder above", !strcmp(m.folder, "card/games"), 1);
    menu_key(&m, MENU_KEY_MENU);
    check("Menu closes everything", m.view, MENU_CLOSED);

    // ---- The touch controls
    save_view("controls.ppm", 0, false);
    save_view("controls_pressed.ppm", PAD_UP | PAD_RIGHT | PAD_B | PAD_START, false);
    check("up", pad(56, 160), PAD_UP);
    check("down", pad(56, 245), PAD_DOWN);
    check("left", pad(15, 200), PAD_LEFT);
    check("right", pad(100, 200), PAD_RIGHT);
    check("right, over the picture's edge", pad(135, 205), PAD_RIGHT);
    check("a diagonal", pad(90, 165), PAD_UP | PAD_RIGHT);
    check("the middle", pad(56, 200), 0);
    check("A", pad(450, 184), PAD_A);
    check("B", pad(397, 236), PAD_B);
    check("between them: both", pad(424, 210), PAD_A | PAD_B);
    check("Select", pad(56, 73), PAD_SELECT);
    check("Start", pad(424, 73), PAD_START);
    check("the picture is for the menu", controls_want(&(touch_point_t){ 0, 240, 100 }), 0);
    check("the panels are not", controls_want(&(touch_point_t){ 0, 5, 5 }), 1);
    const touch_point_t two[2] = { { 0, 15, 200 }, { 1, 450, 184 } };
    check("two fingers", controls_buttons(two, 2), PAD_LEFT | PAD_A);

    printf("menu: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
