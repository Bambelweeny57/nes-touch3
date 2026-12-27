// Plays a game on the PC: nes_run game frames [region] [frame:buttons:length ...] [gun=frame:x:y] [shot=frame,frame...] [-blargg]
// Saves shot_<frame>.ppm, sound.raw (48 kHz mono) and tells how quick it was. -blargg: a test ROM, which tells its result
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "chips.h"

static uint16_t frame[NES_W * NES_H];
static uint8_t wram[NES_WRAM], vram[0x10000];

static void shot(int n)
{
    char name[40];
    sprintf(name, "shot_%05d.ppm", n);
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", NES_W, NES_H);
    for (int i = 0; i < NES_W * NES_H; i++) {
        const uint16_t c = frame[i];
        const uint8_t rgb[3] = { (c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31 };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void screen_text(void)       // of tests that only write on the screen
{
    for (int y = 0; y < 30; y++) {
        char line[33];
        int n = 0;
        for (int x = 0; x < 32; x++) {
            const uint8_t c = ppu.nt[0][y * 32 + x];
            line[x] = c >= 32 && c < 127 ? c : ' ';
            if (line[x] != ' ') n = x + 1;
        }
        line[n] = 0;
        if (n) printf("%s / ", line);
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    uint8_t *file = malloc(16 << 20);
    const size_t size = fread(file, 1, 16 << 20, f);
    fclose(f);
    nes_init(&(nes_memory_t){ wram, vram });
    const int frames = atoi(argv[2]);
    const char *problem = nes_insert(file, size, argc > 3 && argv[3][1] == 0 ? atoi(argv[3]) : 0, argv[1]);
    if (problem) { printf("%s\n", problem); return 3; }
    bool blargg = false;
    for (int i = 3; i < argc; i++) blargg |= !strcmp(argv[i], "-blargg");
    if (!blargg) printf("mapper %d, %u + %u KB, %s%s\n", nes.mapper, cart.prg_size / 1024, cart.chr_rom_size / 1024, nes.pal ? "PAL" : "NTSC", nes.battery ? ", battery" : "");
    FILE *snd = blargg ? NULL : fopen("sound.raw", "wb");
    int peak = 0, reset_in = 0, changes = 0;
    long long total = 0;
    uint32_t hash = 0;
    const clock_t start = clock();
    int n = 1;
    for (; n <= frames; n++) {
        nes.pad[0] = 0;
        nes.gun = nes.gun_trigger = false;
        bool take = n == frames;
        for (int i = 3; i < argc; i++) {
            int at, buttons, len, x, y;
            if (!strncmp(argv[i], "shot=", 5)) {
                for (char *p = argv[i] + 5; *p; p += strcspn(p, ","), p += *p == ',') take |= atoi(p) == n;
            } else if (sscanf(argv[i], "gun=%d:%d:%d", &at, &x, &y) == 3) {
                nes.gun = true;
                nes.gun_x = x;
                nes.gun_y = y;
                nes.gun_trigger = n >= at && n < at + 5;
            } else if (sscanf(argv[i], "%d:%i:%d", &at, &buttons, &len) == 3 && n >= at && n < at + len) nes.pad[0] |= buttons;
        }
        if (reset_in && !--reset_in) nes_reset();
        nes_frame(frame);
        if (snd) fwrite(nes.sound, 2, nes.sound_n, snd);
        total += nes.sound_n;
        for (int i = 0; i < nes.sound_n; i++) if (abs(nes.sound[i]) > peak) peak = abs(nes.sound[i]);
        if (take && !blargg) shot(n);
        if (n % 30 == 0) {
            uint32_t h = 2166136261u;
            for (int i = 0; i < NES_W * NES_H; i++) h = (h ^ frame[i]) * 16777619u;
            changes += h != hash;
            hash = h;
        }
        if (blargg && wram[1] == 0xde && wram[2] == 0xb0 && wram[3] == 0x61) {
            if (wram[0] == 0x81 && !reset_in) reset_in = 40;
            else if (wram[0] < 0x80 && n > 10) break;
        }
    }
    if (blargg) {
        if (wram[1] == 0xde && wram[2] == 0xb0 && wram[3] == 0x61) {
            printf("%s", wram[0] ? "FAILED " : "ok ");
            char *text = (char *)wram + 4;
            for (char *p = text; *p; p++) if (*p == '\n') *p = '/';
            printf("%d %s\n", wram[0], wram[0] ? text : "");
            return wram[0] != 0;
        }
        screen_text();
        printf("\n");
        return 4;
    }
    printf("%.3f ms a frame; %.1f samples; loudest %d; pictures changed %d; pc %04x%s%s\n", (clock() - start) * 1000.0 / CLOCKS_PER_SEC / frames, (double)total / frames,
           peak, changes, cpu.pc, nes.battery_dirty ? "; saved something" : "", nes.jammed ? "; JAMMED" : "");
    fclose(snd);
    return 0;
}
