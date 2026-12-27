// The NES, our own: 6502, picture and sound chips, and the cartridges' mappers. Plain C, no ESP32 code.
//
//   nes_init(&memory); nes_sound_rate(48000);
//   nes_insert(file, size, NES_BY_NAME, name);     then for each picture: nes.pad[0] = ...; nes_frame(picture);
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NES_W 256
#define NES_H 240
#define NES_WRAM 0x20000            // the most a cartridge has
#define NES_SOUND_MAX 1100          // samples a frame

enum { PAD_A = 1, PAD_B = 2, PAD_SELECT = 4, PAD_START = 8, PAD_UP = 16, PAD_DOWN = 32, PAD_LEFT = 64, PAD_RIGHT = 128 };
typedef enum { REGION_AUTO, REGION_NTSC, REGION_PAL } nes_region_t;

typedef struct {
    uint8_t *wram;                  // NES_WRAM bytes: the cartridge's, some of it kept by a battery
    uint8_t *vram;                  // 0x10000 bytes: CHR RAM and more name tables
} nes_memory_t;

typedef struct {
    uint8_t pad[2];                 // PAD_ bits
    bool gun;                       // a light gun in the second socket
    bool gun_trigger;
    int gun_x, gun_y;               // where it points; -1: beside the screen
    bool pal;
    bool vs;                        // an arcade VS System: SELECT puts in a coin
    int mapper;
    uint8_t *battery;               // what to save, or NULL
    int battery_size;
    bool battery_dirty;             // written since it was last cleared
    bool jammed;                    // the program has crashed the CPU
    int16_t *sound;                 // after nes_frame: sound_n samples, mono
    int sound_n;
    uint32_t frames;
} nes_t;
extern nes_t nes;

void nes_init(const nes_memory_t *m);
void nes_sound_rate(int hz);
// file stays ours to read. name: tells the region if the header does not. What is wrong, or NULL.
// The battery's memory is empty after this: load it into nes.battery
const char *nes_insert(const uint8_t *file, size_t size, nes_region_t region, const char *name);
void nes_reset(void);
void nes_frame(uint16_t *picture);  // NES_W x NES_H, RGB565
double nes_hz(void);                // pictures a second
