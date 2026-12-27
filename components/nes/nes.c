// The console: memory, the CPU, joypads, and the frame
#include "chips.h"

nes_t nes;
cpu6502_t cpu;
uint8_t *cpu_map[8];
static uint8_t ram[2048], ciram[2048];
static uint8_t pads[2], strobe;             // what is still to be read
static int sound_hz = 48000;
static uint8_t io_read(uint16_t a);
static void io_write(uint16_t a, uint8_t v);
static void event(void);

static inline uint8_t mem_read(uint16_t a)
{
    if (a < 0x2000) return ram[a & 0x7ff];
    const uint8_t *p = cpu_map[a >> 13];
    return p ? p[a & 0x1fff] : io_read(a);
}

static inline void mem_write(uint16_t a, uint8_t v)
{
    if (a < 0x2000) ram[a & 0x7ff] = v;
    else io_write(a, v);
}

#define CPU_READ(c, a)      mem_read(a)
#define CPU_WRITE(c, a, v)  mem_write(a, v)
#define CPU_EVENT(c)        event()
#define CPU_FN              FAST
#include "cpu6502_core.h"

uint8_t nes_peek(uint16_t a)
{
    const uint8_t *p = cpu_map[a >> 13];
    return p ? p[a & 0x1fff] : a >= 0x6000 ? cart_read(a) : 0;
}

FAST void nes_schedule(void)
{
    int32_t next = ppu_next_event();
    const int32_t sound = apu_next_event();
    if (sound < next) next = sound;
    if (cart.irq_at < next) next = cart.irq_at;
    if (apu_steal) next = cpu.t;
    cpu.event_t = next;
}

static FAST void event(void)
{
    ppu_run(ppu_pos_at(cpu.t) + NMI_EARLY);     // no further than the next cycle
    if (cpu.t >= apu_next_event()) apu_run(cpu.t);
    if (cpu.t >= cart.irq_at) cart.clock();
    if (apu_steal) {                        // the DMC reads: the CPU waits
        cpu.t += apu_steal;
        apu_steal = 0;
    }
    nes_schedule();
}

static uint8_t read_gun(void)
{
    return (ppu_light(nes.gun_x, nes.gun_y) ? 0 : 8) | (nes.gun_trigger ? 0x10 : 0);
}

static FAST uint8_t io_read(uint16_t a)
{
    if (a < 0x4000) return ppu_read(a & 7);
    if (a >= 0x4020) return cart_read(a);
    if (a == 0x4015) return apu_read_status();
    if (a != 0x4016 && a != 0x4017) return a >> 8;      // nothing there: what was last on the bus
    const int n = a & 1;
    if (strobe) pads[n] = nes.pad[nes.vs ? 0 : n];
    const uint8_t v = 0x40 | (pads[n] & 1);
    pads[n] = pads[n] >> 1 | 0x80;
    if (nes.vs) {                           // coins, and the switches inside: all off
        static uint32_t coin_from;
        const bool coin = nes.pad[0] & PAD_SELECT;
        if (!coin) coin_from = nes.frames;
        return (v & 1) | (!n && coin && nes.frames - coin_from < 4 ? 0x20 : 0);
    }
    return n && nes.gun ? 0x40 | read_gun() : v;
}

static FAST void io_write(uint16_t a, uint8_t v)
{
    if (a < 0x4000) {
        ppu_write(a & 7, v);
    } else if (a >= 0x4020) {
        cart_write(a, v);
    } else if (a == 0x4014) {
        const int odd = cpu.t & 1;
        for (int i = 0; i < 256; i++) {
            const uint8_t b = mem_read(v << 8 | i);
            if (!i) ppu_write(4, b);
            else ppu.oam[ppu.oam_a++] = b;
        }
        cpu.poll_t = cpu.t - 1;             // the CPU looks at interrupts before it stops for this
        cpu.t += 513 + odd;
    } else if (a == 0x4016) {
        if (strobe && !(v & 1)) for (int i = 0; i < 2; i++) pads[i] = nes.pad[nes.vs ? 0 : i];
        if (nes.vs) cart_write(a, v);       // a bank for some
        strobe = v & 1;
    } else {
        apu_write(a, v);
    }
}

double nes_hz(void)
{
    return nes.pal ? 26601712.5 / 16 / (312 * 341 / 3.2) : 39375000.0 / 22 / ((262 * 341 - 0.5) / 3);
}

void nes_init(const nes_memory_t *m)
{
    memset(&nes, 0, sizeof nes);
    cart.wram = m->wram;
    cart.chr_ram = m->vram;
    ppu.ciram = ciram;
    ppu_init();
    apu_init();
}

void nes_sound_rate(int hz)
{
    sound_hz = hz;
    apu_rate(nes.pal ? 26601712.5 / 16 : 39375000.0 / 22, hz);
}

static void start(bool power)
{
    cpu.t = 0;
    cpu.event_t = CPU_NEVER;
    ppu_reset(nes.pal);
    apu_reset(nes.pal, power);
    cart_reset();
    strobe = 0;
    cpu_reset(&cpu);
    nes_schedule();
}

const char *nes_insert(const uint8_t *file, size_t size, nes_region_t region, const char *name)
{
    const char *problem = cart_insert(file, size, region, name);
    if (problem) return problem;
    memset(ram, 0, sizeof ram);
    memset(ciram, 0, sizeof ciram);
    memset(ppu.oam, 0xff, sizeof ppu.oam);
    memset(ppu.pal, 0x0f, sizeof ppu.pal);
    memset(&cpu, 0, sizeof cpu);
    ppu.status = 0;
    cpu.z = 1;
    nes.frames = 0;
    nes_sound_rate(sound_hz);
    start(true);
    return NULL;
}

void nes_reset(void) { start(false); }

void nes_frame(uint16_t *picture)
{
    // From the end of one picture to the end of the next: the buttons are read soon after it begins
    ppu.out = picture;
    const int32_t end = NES_H * LINE_DOTS + 10, all = ppu.lines * LINE_DOTS;
    ppu_sync();
    cpu_run(&cpu, ppu_t_of(ppu.pos < end - 100 * LINE_DOTS ? end : all + end - 1));
    event();
    ppu_sync();
    const int32_t t0 = cpu.t & ~1;
    apu_end_frame(t0);
    ppu_rebase(t0);
    cart_rebase(t0);
    cpu.t -= t0;
    if (cpu.irq) cpu.irq_t -= t0;
    if (cpu.nmi_t != CPU_NEVER) cpu.nmi_t -= t0;
    if (cpu.poll_t > INT32_MIN / 2) cpu.poll_t -= t0;
    nes_schedule();
    nes.jammed = cpu.jammed;
    nes.frames++;
}
