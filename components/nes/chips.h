// Between the parts of the NES
#pragma once
#include "cpu6502.h"
#include "nes.h"
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define FAST IRAM_ATTR
#else
#define FAST
#endif

extern cpu6502_t cpu;
enum { IRQ_FRAME = 1, IRQ_DMC = 2, IRQ_CART = 4 };

// ---- nes.c
extern uint8_t *cpu_map[8];             // 8 KB each; NULL: not plain memory
uint8_t nes_peek(uint16_t a);           // as the DMC reads
void nes_schedule(void);                // something that decides cpu.event_t has changed

// ---- ppu.c
enum { LINE_DOTS = 341, NMI_EARLY = 1 };      // the CPU sees an NMI so many dots sooner than it could read the flag
typedef struct {
    uint8_t ctrl, mask, status, oam_a, buffer, bus, x;
    bool w, odd, rendering;
    uint16_t v, t;
    int32_t pos;                        // dots done since the frame began, at line 0
    int32_t base;                       // pos = (cpu.t * mul + base) / div
    int mul, div;
    int lines, nmi_line;
    const uint8_t *chr[8];              // 1 KB each
    uint8_t *nt[4];
    uint8_t chr_writable, nt_read_only; // a bit for each
    uint16_t *out;
    uint8_t *ciram;
    uint8_t oam[256], pal[32];
    // From the cartridge
    void (*latch)(uint16_t a);          // MMC2, 4: a tile was read
    bool line_irq;                      // cart_line wants to be called
    bool mmc5;
} ppu_t;
extern ppu_t ppu;
void ppu_init(void);
void ppu_reset(bool pal);
void ppu_run(int32_t to);               // dots
static inline int32_t ppu_pos_at(int32_t t) { return ((int64_t)t * ppu.mul + ppu.base) / ppu.div; }
int32_t ppu_t_of(int32_t pos);          // the CPU's cycle in which that dot is
static inline void ppu_sync(void) { ppu_run(ppu_pos_at(cpu.t)); }
int32_t ppu_next_event(void);           // CPU time
uint8_t ppu_read(int reg);
void ppu_write(int reg, uint8_t v);
void ppu_rebase(int32_t t0);
bool ppu_light(int x, int y);           // does the gun see something bright there now?

// ---- apu.c
typedef struct { int32_t next; int16_t level; } channel_t;     // next: CPU_NEVER while it is quiet
enum { CH_PULSE1, CH_PULSE2, CH_TRIANGLE, CH_NOISE, CH_DMC, CH_EXTRA, CHANNELS = CH_EXTRA + 9 };
extern channel_t channels[CHANNELS];
extern int channels_n;
extern void (*extra_step)(int ch);      // cartridge sound: channel ch has come to its .next: move that on, set its .level
void apu_init(void);
void apu_rate(double cpu_hz, int hz);
void apu_reset(bool pal, bool power);
void apu_run(int32_t t);
int32_t apu_next_event(void);
uint8_t apu_read_status(void);
void apu_write(uint16_t a, uint8_t v);
void apu_end_frame(int32_t t0);         // sound up to there into nes.sound, and t0 off the clock
extern int apu_steal;                   // cycles the DMC has taken from the CPU

// ---- cart.c: what the mappers have to work with
typedef struct {
    const uint8_t *prg, *chr_rom;
    uint8_t *wram, *chr_ram, *extra_nt;
    uint32_t prg_size, chr_rom_size, chr_ram_size;
    bool chr_is_ram;                    // chr1 and the others choose from
    bool wram_on, wram_locked;
    bool four_screens, vertical;        // as soldered
    int submapper;
    bool nes2;
    // The mapper's own
    uint8_t r[64];
    int32_t irq_at;                     // CPU time at which the mapper's clock has to be run, or CPU_NEVER
    int32_t irq_t;                      // CPU time up to which it has run
    int irq_n, irq_reload, irq_scale;
    bool irq_on, irq_again;
    int32_t written_t;
    int a12_low_t;                      // since when PPU A12 is low; CPU_NEVER: it is high
    void (*write)(uint16_t a, uint8_t v);       // from 0x4020 on, WRAM apart
    int (*read)(uint16_t a);            // 0x4020 on, where cpu_map has nothing. -1: nothing there either
    void (*line)(int line, int dot);    // see ppu_t.line_irq
    void (*clock)(void);                // cpu.t has reached irq_at
    void (*a12)(void);                  // A12 has gone up
    void (*wram_write)(uint16_t a, uint8_t v);  // instead of writing there
} cart_t;
extern cart_t cart;
const char *cart_insert(const uint8_t *file, size_t size, nes_region_t region, const char *name);
void cart_reset(void);
uint8_t cart_read(uint16_t a);
void cart_write(uint16_t a, uint8_t v);
void cart_address(uint16_t v);          // on the PPU's bus, beside the drawing
void cart_rebase(int32_t t0);

enum { MIRROR_V, MIRROR_H, MIRROR_0, MIRROR_1, MIRROR_4 };
void mirror(int how);
void prg8(int slot, int bank);          // slot 0: 0x8000. Banks below 0 count from the end
void prg16(int slot, int bank);
void prg32(int bank);
void prg_at_6000(int bank);             // ROM there; WRAM: wram8
void wram8(int bank);
void chr1(int slot, int bank);
void chr2(int slot, int bank);
void chr4(int slot, int bank);
void chr8(int bank);
static inline void cart_irq(void) { cpu_irq(&cpu, IRQ_CART, cpu.t); }
static inline void cart_irq_off(void) { cpu_irq_off(&cpu, IRQ_CART); }

// ---- mappers.c, mmc5.c, expansion.c
bool mapper_start(int n);               // false: not known
void mmc5_start(void);
void mmc5_bg_tile(uint16_t v, int column, uint8_t *lo, uint8_t *hi, uint8_t *attribute);
void mmc5_sprites(bool on);             // the CHR banks of the sprites, in 8 x 16 mode
void sound_vrc6(void);
void sound_vrc6_write(int reg, uint8_t v);          // 0-2: pulse, 4-6: pulse, 8-10: saw; 3: all of them
void sound_5b(void);
void sound_5b_write(int reg, uint8_t v);
void sound_n163(void);
extern uint8_t n163_ram[128];
void sound_n163_changed(void);
void sound_mmc5(void);
void sound_mmc5_write(int reg, uint8_t v);          // 0x5000 + reg
