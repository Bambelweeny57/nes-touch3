// The mappers: what sits in the cartridges. Each has a start function, which sets the banks and says what to call
// for writes and interrupts, and a line in the table at the end. After documents on nesdev.org
#include "chips.h"

#define r cart.r
#define FITS(a, mask, value) (((a) & (mask)) == (value))

static void vh(bool horizontal) { mirror(horizontal ? MIRROR_H : MIRROR_V); }
static void one(int n) { mirror(n ? MIRROR_1 : MIRROR_0); }
static void vh01(int n) { static const uint8_t how[4] = { MIRROR_V, MIRROR_H, MIRROR_0, MIRROR_1 }; mirror(how[n & 3]); }

static void chr_ram1(int slot, int n)       // where ROM and RAM are mixed
{
    ppu.chr[slot] = cart.chr_ram + (n % (int)(cart.chr_ram_size / 0x400)) * 0x400;
    ppu.chr_writable |= 1 << slot;
}

// ==== Interrupt counters that run with the CPU. Each has a function that brings it up to cpu.t and says when it is due

static int32_t passed(void) { const int32_t n = cpu.t - cart.irq_t; cart.irq_t = cpu.t; return n; }
static void due_in(int32_t n) { cart.irq_at = n < 0 ? CPU_NEVER : cpu.t + n; }

static void down_clock(void)                // 16 bits down; interrupts when it goes below 0. irq_again: and stops
{
    const int32_t n = passed();
    if (!cart.irq_on) { due_in(-1); return; }
    cart.irq_n -= n;
    if (cart.irq_n < 0) {
        cart_irq();
        cart.irq_n &= 0xffff;
        if (cart.irq_again) { cart.irq_on = false; due_in(-1); return; }
    }
    due_in(cart.irq_n + 1);
}

static void after_clock(void)               // irq_n cycles from when it was turned on, once
{
    const int32_t n = passed();
    if (!cart.irq_on) { due_in(-1); return; }
    cart.irq_n -= n;
    if (cart.irq_n <= 0) { cart_irq(); cart.irq_on = false; due_in(-1); }
    else due_in(cart.irq_n);
}

// Konami's: 8 bits up, with each CPU cycle or about once a line (every 341 / 3 cycles)
static void vrc_clock(void)
{
    int32_t n = passed();
    if (!cart.irq_on) { due_in(-1); return; }
    const bool cycles = r[60] & 4;
    if (cycles) {
        cart.irq_n += n;
    } else {
        cart.irq_scale -= 3 * n;
        while (cart.irq_scale <= 0) { cart.irq_scale += 341; cart.irq_n++; }
    }
    while (cart.irq_n > 255) {
        cart_irq();
        cart.irq_n += cart.irq_reload - 256;
    }
    const int left = 256 - cart.irq_n;
    due_in(cycles ? left : (cart.irq_scale + (left - 1) * 341 + 2) / 3);
}

static void vrc_irq_write(int reg, uint8_t v)   // 0: latch, 1: control, 2: acknowledge
{
    vrc_clock();
    if (reg == 0) {
        cart.irq_reload = v;
        return;
    }
    cart_irq_off();
    if (reg == 1) {
        r[60] = v;
        cart.irq_on = v & 2;
        if (cart.irq_on) { cart.irq_n = cart.irq_reload; cart.irq_scale = 341; }
    } else {
        cart.irq_on = r[60] & 1;
    }
    vrc_clock();
}

// ==== Simple ones: a latch or two

#define LATCH(name, ...) static void name##_write(uint16_t a, uint8_t v) { if (a < 0x8000) return; __VA_ARGS__ } \
                         static void name(void) { cart.write = name##_write; name##_write(0x8000, 0); }
#define LATCH_LOW(name, mask, value, ...) static void name##_write(uint16_t a, uint8_t v) { if (!FITS(a, mask, value)) return; __VA_ARGS__ } \
                         static void name(void) { cart.write = cart.wram_write = name##_write; name##_write(value, 0); }

static void nrom(void) {}
LATCH(uxrom, prg16(0, v);)
LATCH(cnrom, chr8(v);)
LATCH(axrom, prg32(v & 15); one(v & 16);)
LATCH(color_dreams, prg32(v & 15); chr8(v >> 4);)
LATCH(cprom, prg32(0); chr4(0, 0); chr4(1, v & 3);)
LATCH(gxrom, prg32(v >> 4 & 15); chr8(v & 15);)
LATCH(bandai70, prg16(0, v >> 4 & 7); chr8(v & 15); if (nes.mapper == 152) one(v & 0x80);)
LATCH(un1rom, prg16(0, v >> 2 & 7);)
LATCH(m180, prg16(0, 0); prg16(1, v & 7);)
LATCH(m97, prg16(0, -1); prg16(1, v & 31); if (v >> 6 == 1) vh(true); if (v >> 6 == 2) vh(false);)
LATCH(m89, prg16(0, v >> 4 & 7); chr8((v & 7) | (v >> 4 & 8)); one(v & 8);)
LATCH(m93, prg16(0, v >> 4 & 7);)
LATCH(m107, prg32(v >> 1); chr8(v);)
LATCH(m148, prg32(v >> 3 & 1); chr8(v & 7);)
LATCH(m241, prg32(v);)
LATCH(m242, (void)v; prg32(a >> 3 & 15); vh(a & 2);)
LATCH(m78, prg16(0, v & 7); chr8(v >> 4); if (cart.submapper == 3 || r[61]) vh(!(v & 8)); else one(v & 8);)
LATCH(m185, chr8(0); if (!(v & 15) || v == 0x13) for (int i = 0; i < 8; i++) { ppu.chr[i] = cart.chr_ram + 0x2000; })
LATCH(m30, prg16(0, v & 31); chr8(v >> 5 & 3); if (r[61]) one(v & 0x80);)
LATCH(m29, prg16(0, v >> 2 & 7); chr8(v & 3);)
LATCH_LOW(m87, 0xe000, 0x6000, chr8(nes.mapper == 101 ? v : (v & 1) << 1 | (v >> 1 & 1));)
LATCH_LOW(m140, 0xe000, 0x6000, prg32(v >> 4 & 3); chr8(v & 15);)
LATCH_LOW(m86, 0xf000, 0x6000, prg32(v >> 4 & 3); chr8((v & 3) | (v >> 4 & 4));)
LATCH_LOW(m184, 0xe000, 0x6000, chr4(0, v & 7); chr4(1, (v >> 4 & 7) | 4);)
LATCH_LOW(m79, 0xe100, 0x4100, prg32(v >> 3 & 1); chr8(v & 7);)
LATCH_LOW(m113, 0xe100, 0x4100, prg32(v >> 3 & 7); chr8((v & 7) | (v >> 3 & 8)); vh(!(v & 0x80));)
LATCH_LOW(m133, 0xe100, 0x4100, prg32(v >> 2 & 1); chr8(v & 3);)
static void m240_write(uint16_t a, uint8_t v) { if (a < 0x6000) { prg32(v >> 4); chr8(v & 15); } }
static void m240(void) { cart.write = m240_write; prg32(0); }
static void m78_start(void) { r[61] = cart.four_screens; cart.four_screens = false; m78(); }
static void m30_start(void) { r[61] = cart.four_screens; cart.four_screens = false; m30(); }

static void m34_write(uint16_t a, uint8_t v)
{
    if (a >= 0x8000) { if (!cart.chr_rom_size || cart.chr_rom_size <= 0x2000) prg32(v); }
    else if (a == 0x7ffd) prg32(v & 1);
    else if (a == 0x7ffe) chr4(0, v & 15);
    else if (a == 0x7fff) chr4(1, v & 15);
}
static void m34(void) { prg32(0); cart.write = cart.wram_write = m34_write; }

static void m71_write(uint16_t a, uint8_t v)
{
    if (a >= 0xc000) prg16(0, v & 15);
    else if (FITS(a, 0xf000, 0x9000)) one(v & 16);          // only Fire Hawk
}
static void m71(void) { cart.write = m71_write; }

static void m232_write(uint16_t a, uint8_t v)
{
    if (a < 0x8000) return;
    if (a < 0xc000) r[0] = v >> 1 & 12;
    else r[1] = v & 3;
    prg16(0, r[0] | r[1]);
    prg16(1, r[0] | 3);
}
static void m232(void) { cart.write = m232_write; r[0] = r[1] = 0; m232_write(0xc000, 0); }

static void m72_write(uint16_t a, uint8_t v)                // 72, 92: a bit has to go up for each
{
    if (a < 0x8000) return;
    const uint8_t up = v & ~r[0];
    r[0] = v;
    if (up & 0x80) prg16(nes.mapper == 92, v & 15);
    if (up & 0x40) chr8(v & 15);
}
static void m72(void) { cart.write = m72_write; r[0] = 0; }

static void m99_write(uint16_t a, uint8_t v)
{
    if (a != 0x4016) return;
    chr8(v >> 2 & 1);
    if (cart.prg_size > 0x8000) prg8(0, v & 4);
}
static void m99(void) { cart.write = m99_write; prg32(0); }

// ==== MMC1

static void mmc1_use(void)
{
    // r: 0 control, 1 and 2 CHR, 3 PRG, 4 the shift register, 5 how many bits are in it
    static const uint8_t how[4] = { MIRROR_0, MIRROR_1, MIRROR_V, MIRROR_H };
    mirror(how[r[0] & 3]);
    if (r[0] & 16) { chr4(0, r[1]); chr4(1, r[2]); }
    else { chr4(0, r[1] & ~1); chr4(1, r[1] | 1); }
    const int half = cart.prg_size > 0x40000 ? r[1] & 16 : 0, bank = r[3] & 15;
    switch (r[0] >> 2 & 3) {
    case 0: case 1: prg16(0, half | (bank & 14)); prg16(1, half | bank | 1); break;
    case 2: prg16(0, half); prg16(1, half | bank); break;
    case 3: prg16(0, half | bank); prg16(1, half | 15); break;
    }
    wram8(cart.chr_is_ram && nes.battery ? r[1] >> 2 & 3 : 0);
    if (r[3] & 16 && nes.mapper != 155) { cart.wram_on = false; cpu_map[3] = NULL; }
}

static void mmc1_write(uint16_t a, uint8_t v)
{
    if (a < 0x8000) return;
    const bool twice = cpu.t - cart.written_t < 2;          // the second write of INC and the like does not count
    cart.written_t = cpu.t;
    if (v & 0x80) {
        r[4] = r[5] = 0;
        r[0] |= 12;
        mmc1_use();
        return;
    }
    if (twice) return;
    r[4] |= (v & 1) << r[5];
    if (++r[5] < 5) return;
    r[a >> 13 & 3] = r[4];
    r[4] = r[5] = 0;
    mmc1_use();
}
static void mmc1(void) { cart.write = mmc1_write; memset(r, 0, 6); r[0] = 12; mmc1_use(); }

// ==== MMC3, and what others have made of it

static void (*m3_prg)(int slot, int n), (*m3_chr)(int slot, int n);
static struct { int prg_and, prg_or, chr_and, chr_or; } outer;      // which part of a multi game cartridge

static void mmc3_prg(int slot, int n) { prg8(slot, (n & outer.prg_and) | outer.prg_or); }
static void mmc3_chr(int slot, int n) { chr1(slot, (n & outer.chr_and) | outer.chr_or); }

static void mmc3_use(void)      // r: 0-7 the banks, 8 which is written, 9 mirroring, 10 WRAM
{
    const int c = r[8] & 0x80 ? 4 : 0, p = r[8] & 0x40 ? 2 : 0;
    m3_chr(c + 0, r[0] & ~1); m3_chr(c + 1, r[0] | 1);
    m3_chr(c + 2, r[1] & ~1); m3_chr(c + 3, r[1] | 1);
    for (int i = 0; i < 4; i++) m3_chr((c ^ 4) + i, r[2 + i]);
    m3_prg(p, r[6]);
    m3_prg(1, r[7]);
    m3_prg(p ^ 2, 0xfe);
    m3_prg(3, 0xff);
}

static void mmc3_count(void)
{
    if (!cart.irq_n || cart.irq_again) { cart.irq_n = cart.irq_reload; cart.irq_again = false; }
    else cart.irq_n--;
    if (!cart.irq_n && cart.irq_on) cart_irq();
}

static FAST void mmc3_line(int line, int dot)
{
    const int32_t t = ppu_t_of((line < 0 ? ppu.lines - 1 : line) * LINE_DOTS + dot - NMI_EARLY);
    const int32_t now = cpu.t;
    cpu.t = t;                                  // the interrupt is of then
    mmc3_count();
    cpu.t = now;
    cart.a12_low_t = CPU_NEVER;
}

static void mmc3_write(uint16_t a, uint8_t v)
{
    switch (a & 0xe001) {
    case 0x8000: r[8] = v; mmc3_use(); break;
    case 0x8001: r[r[8] & 7] = v; mmc3_use(); break;
    case 0xa000: r[9] = v; if (nes.mapper != 118) vh(v & 1); break;
    case 0xa001: r[10] = v; cart.wram_locked = (v & 0xc0) == 0xc0; break;
    case 0xc000: cart.irq_reload = v; break;
    case 0xc001: cart.irq_n = 0; cart.irq_again = true; break;
    case 0xe000: cart.irq_on = false; cart_irq_off(); break;
    case 0xe001: cart.irq_on = true; break;
    }
}

static void mmc3(void)
{
    static const uint8_t begin[11] = { 0, 2, 4, 5, 6, 7, 0, 1 };
    memcpy(r, begin, sizeof begin);
    outer.prg_and = outer.chr_and = -1;
    if (cart.chr_rom_size > 0x40000 || !cart.chr_rom_size) outer.chr_and = 0xff;
    outer.prg_and = 0xff;
    outer.prg_or = outer.chr_or = 0;
    m3_prg = mmc3_prg;
    m3_chr = mmc3_chr;
    cart.write = mmc3_write;
    cart.line = mmc3_line;
    cart.a12 = mmc3_count;
    ppu.line_irq = true;
    mmc3_use();
}

static void set_outer(int prg_and, int prg_or, int chr_and, int chr_or)
{
    outer.prg_and = prg_and; outer.prg_or = prg_or;
    outer.chr_and = chr_and; outer.chr_or = chr_or;
    mmc3_use();
}

static void tksrom_chr(int slot, int n)         // 118: CHR bit 7 is the name table
{
    chr1(slot, n & 0x7f);
    if (slot < 4) ppu.nt[slot] = ppu.ciram + (n & 0x80 ? 0x400 : 0);
}
static void m118(void) { mmc3(); m3_chr = tksrom_chr; mmc3_use(); }

static void mixed_chr(int slot, int n)          // some banks are RAM
{
    bool ram = false;
    int at = n;
    switch (nes.mapper) {
    case 119: ram = n & 0x40; at = n & 7; break;
    case 74: ram = (n & ~1) == 8; at = n & 1; break;
    case 191: ram = n & 0x80; at = n & 7; break;
    case 192: ram = (n & ~3) == 8; at = n & 3; break;
    case 194: ram = n < 2; break;
    case 195: ram = n < 4; break;
    }
    if (ram) chr_ram1(slot, at);
    else chr1(slot, n);
}
static void m119(void) { mmc3(); m3_chr = mixed_chr; mmc3_use(); }

static void m4_low(uint16_t a, uint8_t v)       // multi game cartridges with a register at 0x6000
{
    switch (nes.mapper) {
    case 37: {
        const int n = v & 7;
        set_outer(n >= 4 && n < 7 ? 15 : 7, n < 3 ? 0 : n == 3 ? 8 : n < 7 ? 16 : 24, 0x7f, (n & 4) << 5);
        break;
    }
    case 47: set_outer(15, (v & 1) << 4, 0x7f, (v & 1) << 7); break;
    case 49:
        set_outer(15, v >> 2 & 0x30, 0x7f, (v & 0xc0) << 1);
        r[20] = v;
        if (!(v & 1)) prg32(v >> 4 & 3);
        break;
    case 52:
        if (r[21]) return;
        r[21] = v & 0x80;
        set_outer(v & 8 ? 15 : 31, ((v & 6) | (v >> 3 & v & 1)) << 4, v & 0x40 ? 0x7f : 0xff, ((v >> 4 & 2) | (v & 4) | (v >> 6 & v >> 4 & 1)) << 7);
        break;
    case 45:
        if (r[23] & 0x40) return;
        r[20 + r[24]] = v;
        r[24] = (r[24] + 1) & 3;
        set_outer(~r[23] & 0x3f, r[21], 0xff >> (~r[22] & 15), r[20] | (r[22] & 0xf0) << 4);
        break;
    case 115:
        if (a & 1) set_outer(0xff, 0, 0xff, (v & 1) << 8);
        else r[20] = v;
        mmc3_use();
        break;
    case 189: r[20] = v | v >> 4; mmc3_use(); break;
    }
}
static void m115_prg(int slot, int n)
{
    if (r[20] & 0x80) prg8(slot, slot < 2 || r[20] & 0x20 ? (r[20] & 15) * 2 + (slot & 1) : n);
    else prg8(slot, n);
}
static void m189_prg(int slot, int n) { (void)n; prg8(slot, (r[20] & 7) * 4 + slot); }
static void m49_prg(int slot, int n) { if (r[20] & 1) mmc3_prg(slot, n); else prg8(slot, (r[20] >> 4 & 3) * 4 + slot); }
static void m189_low(uint16_t a, uint8_t v) { if (a >= 0x8000) mmc3_write(a, v); else if (a >= 0x4120) m4_low(a, v); }

static void mmc3_multi(void)
{
    memset(r + 20, 0, 5);
    mmc3();
    cart.wram_write = m4_low;
    if (nes.mapper == 115) m3_prg = m115_prg;
    if (nes.mapper == 49) m3_prg = m49_prg;
    if (nes.mapper == 189) { m3_prg = m189_prg; cart.write = m189_low; }
    if (nes.mapper == 45) { r[22] = 15; r[24] = 0; m4_low(0x6000, 0); r[22] = 15; r[24] = 0; set_outer(0x3f, 0, 0xff, 0); }
    else if (nes.mapper == 49 || nes.mapper == 189) mmc3_use();
    else if (nes.mapper != 115) { m4_low(0x6000, 0); r[21] = 0; }
}

static void m44_write(uint16_t a, uint8_t v)
{
    mmc3_write(a, v);
    if ((a & 0xe001) != 0xa001) return;
    const int n = (v & 7) == 7 ? 6 : v & 7;
    set_outer(n < 6 ? 15 : 31, n << 4, n < 6 ? 0x7f : 0xff, n << 7);
}
static void m44(void) { mmc3(); cart.write = m44_write; set_outer(15, 0, 0x7f, 0); }

static void m245_prg(int slot, int n) { prg8(slot, (n & 0x3f) | (r[0] & 2) << 5); }
static void m245(void) { mmc3(); m3_prg = m245_prg; mmc3_use(); }
static void m250_write(uint16_t a, uint8_t v) { (void)v; mmc3_write((a & 0xe000) | (a >> 10 & 1), a); }
static void m250(void) { mmc3(); cart.write = m250_write; }

// The earlier chip without interrupts (206), and Namco's relations of it
static void m206_use(void)
{
    if (nes.mapper == 76) {
        for (int i = 0; i < 4; i++) chr2(i, r[2 + i] & 0x3f);
    } else {
        const int high = nes.mapper == 88 || nes.mapper == 154 ? 0x40 : 0;
        for (int i = 0; i < 2; i++) { chr1(2 * i, r[i] & 0x3e); chr1(2 * i + 1, (r[i] & 0x3e) | 1); }
        for (int i = 0; i < 4; i++) chr1(4 + i, (r[2 + i] & 0x3f) | high);
        if (nes.mapper == 95) for (int i = 0; i < 4; i++) ppu.nt[i] = ppu.ciram + (r[i / 2] & 0x20 ? 0x400 : 0);
    }
    prg8(0, r[6] & 15);
    prg8(1, r[7] & 15);
}
static void m206_write(uint16_t a, uint8_t v)
{
    if (nes.mapper == 154 && a >= 0x8000) one(v & 0x40);
    if (a < 0x8000 || a >= 0xa000) return;
    if (a & 1) r[r[8] & 7] = v;
    else r[8] = v;
    m206_use();
}
static void m206(void) { cart.write = m206_write; memset(r, 0, 9); r[7] = 1; m206_use(); }

static void m112_write(uint16_t a, uint8_t v)
{
    switch (a & 0xe001) {
    case 0x8000: r[8] = v & 7; break;
    case 0xa000: r[r[8]] = v; break;
    case 0xe000: vh(v & 1); break;
    }
    prg8(0, r[0]); prg8(1, r[1]);
    chr2(0, r[2] >> 1); chr2(1, r[3] >> 1);
    for (int i = 0; i < 4; i++) chr1(4 + i, r[4 + i]);
}
static void m112(void) { cart.write = m112_write; memset(r, 0, 9); m112_write(0, 0); }

// Tengen's RAMBO-1 (64), and with name tables from CHR (158)
static void rambo_use(void)
{
    const int c = r[17] & 0x80 ? 4 : 0;
    int b[8];
    b[0] = r[0]; b[1] = r[17] & 0x20 ? r[8] : r[0] | 1;
    b[2] = r[1]; b[3] = r[17] & 0x20 ? r[9] : r[1] | 1;
    if (!(r[17] & 0x20)) { b[0] &= ~1; b[2] &= ~1; }
    for (int i = 0; i < 4; i++) b[4 + i] = r[2 + i];
    for (int i = 0; i < 8; i++) {
        chr1(i ^ c, nes.mapper == 158 ? b[i] & 0x7f : b[i]);
        if (nes.mapper == 158 && (i ^ c) < 4) ppu.nt[i ^ c] = ppu.ciram + (b[i] & 0x80 ? 0x400 : 0);
    }
    if (r[17] & 0x40) { prg8(0, r[15]); prg8(1, r[6]); prg8(2, r[7]); }
    else { prg8(0, r[6]); prg8(1, r[7]); prg8(2, r[15]); }
    prg8(3, -1);
}
static void rambo_count(void)
{
    if (cart.irq_again) { cart.irq_n = cart.irq_reload + (cart.irq_reload ? 1 : 0); cart.irq_again = false; }
    else if (!cart.irq_n) cart.irq_n = cart.irq_reload;
    else cart.irq_n--;
    if (!cart.irq_n && cart.irq_on) cart_irq();
}
static void rambo_line(int line, int dot) { (void)line; (void)dot; if (!r[18]) rambo_count(); }
static void rambo_clock(void)               // or every 4 cycles
{
    if (!r[18]) { due_in(-1); cart.irq_t = cpu.t; return; }
    while (cpu.t - cart.irq_t >= 4) { cart.irq_t += 4; rambo_count(); }
    cart.irq_at = cart.irq_t + 4;
}
static void rambo_write(uint16_t a, uint8_t v)
{
    switch (a & 0xe001) {
    case 0x8000: r[17] = v; rambo_use(); break;
    case 0x8001: r[r[17] & 15] = v; rambo_use(); break;
    case 0xa000: if (nes.mapper != 158) vh(v & 1); break;
    case 0xc000: cart.irq_reload = v; break;
    case 0xc001: rambo_clock(); cart.irq_again = true; r[18] = v & 1; cart.irq_t = cpu.t; rambo_clock(); break;
    case 0xe000: cart.irq_on = false; cart_irq_off(); break;
    case 0xe001: cart.irq_on = true; break;
    }
}
static void rambo(void)
{
    memset(r, 0, 20);
    r[7] = 1; r[15] = 2;
    cart.write = rambo_write;
    cart.line = rambo_line;
    cart.clock = rambo_clock;
    ppu.line_irq = true;
    rambo_use();
}

// ==== MMC2 and 4: reading two certain tiles changes the bank

static void mmc2_use(void) { chr4(0, r[r[4] ? 1 : 0]); chr4(1, r[r[5] ? 3 : 2]); }
static FAST void mmc2_latch(uint16_t a)
{
    const int tile = a & 0x0ff8, side = a >> 12 & 1;
    int to;
    if (tile == 0xfd8) to = 0;
    else if (tile == 0xfe8) to = 1;
    else return;
    if (r[4 + side] == to) return;
    r[4 + side] = to;
    chr4(side, r[2 * side + to]);
}
static void mmc2_write(uint16_t a, uint8_t v)
{
    if (a < 0xa000) return;
    if (a < 0xb000) { if (nes.mapper == 9) prg8(0, v & 15); else prg16(0, v & 15); }
    else if (a < 0xf000) { r[(a >> 12) - 11] = v & 31; mmc2_use(); }
    else vh(v & 1);
}
static void mmc2(void)
{
    memset(r, 0, 6);
    r[4] = r[5] = 1;
    cart.write = mmc2_write;
    ppu.latch = mmc2_latch;
    if (nes.mapper == 9) { prg8(1, -3); prg8(2, -2); prg8(3, -1); }
    mmc2_use();
}

// ==== Konami's VRCs

static void vrc1_write(uint16_t a, uint8_t v)
{
    switch (a >> 12) {
    case 8: prg8(0, v & 15); break;
    case 9: vh(v & 1); r[2] = v; break;
    case 10: prg8(1, v & 15); break;
    case 12: prg8(2, v & 15); break;
    case 14: r[0] = v & 15; break;
    case 15: r[1] = v & 15; break;
    }
    chr4(0, r[0] | (r[2] & 2) << 3);
    chr4(1, r[1] | (r[2] & 4) << 2);
}
static void vrc1(void) { memset(r, 0, 3); cart.write = vrc1_write; }

static void vrc3_clock(void)
{
    const int32_t n = passed();
    if (!cart.irq_on) { due_in(-1); return; }
    const int top = r[60] & 4 ? 0x100 : 0x10000, keep = cart.irq_n & ~(top - 1) & 0xffff;
    int low = (cart.irq_n & (top - 1)) + n;
    if (low >= top) { cart_irq(); low += (cart.irq_reload & (top - 1)) - top; }
    cart.irq_n = keep | (low & (top - 1));
    due_in(top - low);
}
static void vrc3_write(uint16_t a, uint8_t v)
{
    vrc3_clock();
    const int n = a >> 12;
    if (n >= 8 && n < 12) cart.irq_reload = (cart.irq_reload & ~(15 << 4 * (n - 8))) | (v & 15) << 4 * (n - 8);
    else if (n == 12) { cart_irq_off(); r[60] = v; cart.irq_on = v & 2; if (cart.irq_on) cart.irq_n = cart.irq_reload; }
    else if (n == 13) { cart_irq_off(); cart.irq_on = r[60] & 1; }
    else if (n == 15) prg16(0, v & 7);
    vrc3_clock();
}
static void vrc3(void) { cart.write = vrc3_write; cart.clock = vrc3_clock; r[60] = 0; }

static void vrc4_use(void)      // r: 0-7 CHR low, 8-15 high, 16 and 17 PRG, 18 mode
{
    for (int i = 0; i < 8; i++) {
        const int n = r[i] | r[8 + i] << 4;
        chr1(i, nes.mapper == 22 ? n >> 1 : n);
    }
    prg8(r[18] & 2 ? 2 : 0, r[16]);
    prg8(1, r[17]);
    prg8(r[18] & 2 ? 0 : 2, -2);
}
static void vrc4_write(uint16_t a, uint8_t v)
{
    // Which address lines the chip has as its A0 and A1 differs. The two sorts of one mapper number: both at once
    int x = 0;
    switch (nes.mapper) {
    case 21: x = (a >> 1 & 3) | (a >> 6 & 3); break;
    case 22: x = (a >> 1 & 1) | (a << 1 & 2); break;
    case 23: x = (a & 3) | (a >> 2 & 3); break;
    case 25: x = (a >> 1 & 1) | (a << 1 & 2) | (a >> 3 & 1) | (a >> 1 & 2); break;
    }
    const int n = a >> 12;
    if (n < 8) return;
    if (n == 8) r[16] = v & 31;
    else if (n == 10) r[17] = v & 31;
    else if (n == 9) { if (x < 2 || nes.mapper == 22) { if (v != 0xff) vh01(nes.mapper == 22 ? v & 1 : v); } else r[18] = v; }
    else if (n < 15) {
        const int slot = (n - 11) * 2 + (x >> 1);
        if (x & 1) r[8 + slot] = v & 31;
        else r[slot] = v & 15;
    } else {
        if (x == 0) vrc_irq_write(0, (cart.irq_reload & 0xf0) | (v & 15));
        else if (x == 1) vrc_irq_write(0, (cart.irq_reload & 15) | v << 4);
        else vrc_irq_write(x - 1, v);
        return;
    }
    vrc4_use();
}
static void vrc4(void) { memset(r, 0, 20); r[60] = 0; r[17] = 1; cart.write = vrc4_write; cart.clock = vrc_clock; vrc4_use(); }

static void vrc6_write(uint16_t a, uint8_t v)
{
    const int x = nes.mapper == 26 ? (a >> 1 & 1) | (a << 1 & 2) : a & 3, n = a >> 12;
    switch (n) {
    case 8: prg16(0, v & 15); break;
    case 9: case 10: sound_vrc6_write((n - 9) * 4 + x, v); break;
    case 11: if (x == 3) vh01(v >> 2); else sound_vrc6_write(8 + x, v); break;
    case 12: prg8(2, v & 31); break;
    case 13: chr1(x, v); break;
    case 14: chr1(4 + x, v); break;
    case 15: if (x < 3) vrc_irq_write(x, v); break;
    }
}
static void vrc6(void) { r[60] = 0; cart.write = vrc6_write; cart.clock = vrc_clock; sound_vrc6(); }

static void vrc7_write(uint16_t a, uint8_t v)
{
    const int x = (a & 0x18) != 0, n = a >> 12;
    if (n == 8) prg8(x, v & 63);
    else if (n == 9) { if (!x) prg8(2, v & 63); }       // its sound chip (an FM one) is not there
    else if (n >= 10 && n < 14) chr1((n - 10) * 2 + x, v);
    else if (n == 14) { if (x) vrc_irq_write(0, v); else vh01(v); }
    else if (n == 15) vrc_irq_write(1 + x, v);
}
static void vrc7(void) { r[60] = 0; cart.write = vrc7_write; cart.clock = vrc_clock; }

// ==== Namco 163, and 175 / 340 (210)

static void n163_clock(void)
{
    const int32_t n = passed();
    if (!cart.irq_on || cart.irq_n >= 0x7fff) { due_in(-1); return; }
    cart.irq_n += n;
    if (cart.irq_n >= 0x7fff) { cart.irq_n = 0x7fff; cart_irq(); due_in(-1); }
    else due_in(0x7fff - cart.irq_n);
}
static void n163_table(int i, int n)
{
    if (n >= 0xe0) {
        ppu.nt[i] = ppu.ciram + (n & 1) * 0x400;
        ppu.nt_read_only &= ~(1 << i);
    } else {
        ppu.nt[i] = (uint8_t *)cart.chr_rom + (n * 0x400) % (cart.chr_rom_size ? cart.chr_rom_size : 0x400);
        ppu.nt_read_only |= 1 << i;
    }
}
static int n163_read(uint16_t a)
{
    if (a >= 0x4800 && a < 0x5000) {
        const uint8_t v = n163_ram[r[20] & 0x7f];
        if (r[20] & 0x80) r[20] = 0x80 | ((r[20] + 1) & 0x7f);
        return v;
    }
    n163_clock();
    if (a >= 0x5000 && a < 0x5800) return cart.irq_n & 0xff;
    if (a >= 0x5800 && a < 0x6000) return cart.irq_n >> 8 | cart.irq_on << 7;
    return -1;
}
static void n163_write(uint16_t a, uint8_t v)
{
    const int n = a >> 11;                              // 9: 0x4800
    n163_clock();
    if (n == 9) {
        if (nes.mapper == 19) {
            apu_run(cpu.t);
            n163_ram[r[20] & 0x7f] = v;
            sound_n163_changed();
        }
        if (r[20] & 0x80) r[20] = 0x80 | ((r[20] + 1) & 0x7f);
    } else if (n == 10) { cart.irq_n = (cart.irq_n & 0x7f00) | v; cart_irq_off(); }
    else if (n == 11) { cart.irq_n = (cart.irq_n & 0xff) | (v & 0x7f) << 8; cart.irq_on = v & 0x80; cart_irq_off(); }
    else if (n >= 16 && n < 24) {
        const int slot = n - 16;
        if (nes.mapper == 19 && v >= 0xe0 && !(r[21] & (slot < 4 ? 0x40 : 0x80))) {
            ppu.chr[slot] = ppu.ciram + (v & 1) * 0x400;
            ppu.chr_writable |= 1 << slot;
        } else {
            chr1(slot, v);
        }
    } else if (n >= 24 && n < 28) { if (nes.mapper == 19) n163_table(n - 24, v); }
    else if (n == 28) {
        prg8(0, v & 63);
        static const uint8_t how[4] = { MIRROR_0, MIRROR_V, MIRROR_1, MIRROR_H };
        if (nes.mapper == 210 && cart.submapper != 1 && (cart.submapper == 2 || !nes.battery)) mirror(how[v >> 6]);
    } else if (n == 29) { prg8(1, v & 63); r[21] = v; }
    else if (n == 30) prg8(2, v & 63);
    else if (n == 31) r[20] = v;
    n163_clock();
}
static void n163(void)
{
    r[20] = r[21] = 0;
    cart.write = n163_write;
    cart.read = n163_read;
    cart.clock = n163_clock;
    if (nes.mapper == 19) sound_n163();
}

// ==== Sunsoft

static void fme7_clock(void)
{
    const int32_t n = passed();
    if (!(r[17] & 0x80)) { due_in(-1); return; }
    cart.irq_n -= n;
    if (cart.irq_n < 0) { cart.irq_n &= 0xffff; if (r[17] & 1) cart_irq(); }
    due_in(cart.irq_n + 1);
}
static void fme7_write(uint16_t a, uint8_t v)
{
    if (a >= 0xc000) { sound_5b_write(a >> 13 & 1, v); return; }
    if (a < 0x8000) return;
    if (a < 0xa000) { r[16] = v & 15; return; }
    const int n = r[16];
    if (n < 8) chr1(n, v);
    else if (n == 8) {
        if (!(v & 0x40)) prg_at_6000(v & 63);
        else if (v & 0x80) wram8(0);
        else { cart.wram_on = false; cpu_map[3] = NULL; }
    }
    else if (n < 12) prg8(n - 9, v & 63);
    else if (n == 12) vh01(v);
    else {
        fme7_clock();
        if (n == 13) { r[17] = v; cart_irq_off(); }
        else if (n == 14) cart.irq_n = (cart.irq_n & 0xff00) | v;
        else cart.irq_n = (cart.irq_n & 0xff) | v << 8;
        fme7_clock();
    }
}
static void fme7(void) { r[16] = r[17] = 0; cart.write = fme7_write; cart.clock = fme7_clock; sound_5b(); }

static void m67_write(uint16_t a, uint8_t v)
{
    if (a < 0x8000 || !(a & 0x800)) return;
    const int n = a >> 12;
    down_clock();
    if (n < 12) chr2(n - 8, v);
    else if (n == 12) {
        if (!r[0]) cart.irq_n = (cart.irq_n & 0xff) | v << 8;
        else cart.irq_n = (cart.irq_n & 0xff00) | v;
        r[0] ^= 1;
    }
    else if (n == 13) { r[0] = 0; cart.irq_on = v & 16; cart_irq_off(); }
    else if (n == 14) vh01(v);
    else prg16(0, v & 15);
    down_clock();
}
static void m67(void) { r[0] = 0; cart.irq_again = true; cart.write = m67_write; cart.clock = down_clock; }

static void m68_write(uint16_t a, uint8_t v)
{
    const int n = a >> 12;
    if (n < 8) return;
    if (n < 12) { chr2(n - 8, v); return; }
    if (n == 15) { prg16(0, v & 15); return; }
    r[n - 12] = v;                              // the name tables can be in the ROM
    vh01(r[2]);
    if (!(r[2] & 16)) return;
    static const uint8_t which[4][4] = { { 0, 1, 0, 1 }, { 0, 0, 1, 1 }, { 0, 0, 0, 0 }, { 1, 1, 1, 1 } };
    for (int i = 0; i < 4; i++)
        ppu.nt[i] = (uint8_t *)cart.chr_rom + ((r[which[r[2] & 3][i]] | 0x80) * 0x400) % (cart.chr_rom_size ? cart.chr_rom_size : 0x400);
    ppu.nt_read_only = 15;
}
static void m68(void) { memset(r, 0, 3); cart.write = m68_write; }

// ==== Bandai FCG (16), Jaleco SS 88006 (18), Irem (32, 65), Taito (33, 48, 80, 82, 207)

static void m16_clock(void)
{
    const int32_t n = passed();
    if (!cart.irq_on) { due_in(-1); return; }
    const int was = cart.irq_n;
    cart.irq_n = (was - n) & 0xffff;
    if (was < n || !cart.irq_n) cart_irq();
    due_in(cart.irq_n ? cart.irq_n : 0x10000);
}
static void m16_write(uint16_t a, uint8_t v)
{
    if (a < 0x6000) return;
    const int n = a & 15;
    m16_clock();
    if (n < 8) { if (nes.mapper != 153) chr1(n, v); else { r[0] = v & 1; prg16(1, 15 | r[0] << 4); } }
    else if (n == 8) prg16(0, (v & 15) | (nes.mapper == 153 ? r[0] << 4 : 0));
    else if (n == 9) vh01(v);
    else if (n == 10) { cart.irq_on = v & 1; cart.irq_n = cart.irq_reload; cart_irq_off(); }
    else if (n == 11) cart.irq_reload = (cart.irq_reload & 0xff00) | v;
    else if (n == 12) cart.irq_reload = (cart.irq_reload & 0xff) | v << 8;
    m16_clock();
}
static int m16_read(uint16_t a) { (void)a; return 0; }      // the serial memory: always says yes
static void m16(void)
{
    r[0] = 0;
    cart.write = m16_write;
    cart.clock = m16_clock;
    if (nes.mapper == 153) return;
    cart.wram_write = m16_write;
    cart.read = m16_read;
    cart.wram_on = false;
    cpu_map[3] = NULL;
}

static void m18_clock(void)
{
    const int32_t n = passed();
    if (!cart.irq_on) { due_in(-1); return; }
    const int mask = r[60] & 8 ? 15 : r[60] & 4 ? 0xff : r[60] & 2 ? 0xfff : 0xffff;
    int low = (cart.irq_n & mask) - n;
    if (low < 0) { cart_irq(); low &= mask; }
    cart.irq_n = (cart.irq_n & ~mask) | low;
    due_in(low + 1);
}
static void m18_write(uint16_t a, uint8_t v)
{
    if (a < 0x8000) return;
    const int n = ((a >> 12) - 8) * 4 + (a & 3), i = n >> 1, high = n & 1;
    v &= 15;
    if (n < 24) {
        if (high) r[i] = (r[i] & 15) | v << 4;
        else r[i] = (r[i] & 0xf0) | v;
        if (i < 3) prg8(i, r[i]);
        else if (i >= 4) chr1(i - 4, r[i]);
        return;
    }
    m18_clock();
    if (n < 28) cart.irq_reload = (cart.irq_reload & ~(15 << 4 * (n - 24))) | v << 4 * (n - 24);
    else if (n == 28) { cart.irq_n = cart.irq_reload; cart_irq_off(); }
    else if (n == 29) { r[60] = v; cart.irq_on = v & 1; cart_irq_off(); }
    else if (n == 30) { static const uint8_t how[4] = { MIRROR_H, MIRROR_V, MIRROR_0, MIRROR_1 }; mirror(how[v & 3]); }
    m18_clock();
}
static void m18(void) { memset(r, 0, 16); r[60] = 0; cart.write = m18_write; cart.clock = m18_clock; }

static void m32_write(uint16_t a, uint8_t v)
{
    switch (a >> 12) {
    case 8: r[0] = v; break;
    case 9: r[2] = v; vh(v & 1); break;
    case 10: r[1] = v; break;
    case 11: chr1(a & 7, v); return;
    }
    prg8(r[2] & 2 ? 2 : 0, r[0] & 31);
    prg8(1, r[1] & 31);
    prg8(r[2] & 2 ? 0 : 2, -2);
}
static void m32(void) { memset(r, 0, 3); r[1] = 1; cart.write = m32_write; }

static void m65_clock(void)
{
    const int32_t n = passed();
    if (!cart.irq_on || !cart.irq_n) { due_in(-1); return; }
    cart.irq_n -= n;
    if (cart.irq_n <= 0) { cart.irq_n = 0; cart_irq(); due_in(-1); }
    else due_in(cart.irq_n);
}
static void m65_write(uint16_t a, uint8_t v)
{
    m65_clock();
    switch (a >> 12) {
    case 8: prg8(0, v); break;
    case 10: prg8(1, v); break;
    case 12: prg8(2, v); break;
    case 11: chr1(a & 7, v); break;
    case 9:
        switch (a & 7) {
        case 1: vh(v & 0x80); break;
        case 3: cart.irq_on = v & 0x80; cart_irq_off(); break;
        case 4: cart.irq_n = cart.irq_reload; cart_irq_off(); break;
        case 5: cart.irq_reload = (cart.irq_reload & 0xff) | v << 8; break;
        case 6: cart.irq_reload = (cart.irq_reload & 0xff00) | v; break;
        }
        break;
    }
    m65_clock();
}
static void m65(void) { cart.write = m65_write; cart.clock = m65_clock; }

static void m33_write(uint16_t a, uint8_t v)
{
    switch (a & 0xe003) {
    case 0x8000: prg8(0, v & 63); if (nes.mapper == 33) vh(v & 0x40); break;
    case 0x8001: prg8(1, v & 63); break;
    case 0x8002: chr2(0, v); break;
    case 0x8003: chr2(1, v); break;
    case 0xa000: case 0xa001: case 0xa002: case 0xa003: chr1(4 + (a & 3), v); break;
    case 0xc000: cart.irq_reload = v ^ 0xff; break;
    case 0xc001: cart.irq_n = 0; cart.irq_again = true; break;
    case 0xc002: cart.irq_on = true; break;
    case 0xc003: cart.irq_on = false; cart_irq_off(); break;
    case 0xe000: if (nes.mapper == 48) vh(v & 0x40); break;
    }
}
static void m33(void)
{
    cart.write = m33_write;
    if (nes.mapper == 33) return;
    cart.line = mmc3_line;
    cart.a12 = mmc3_count;
    ppu.line_irq = true;
}

static void m80_write(uint16_t a, uint8_t v)        // 80 and 207
{
    if (a < 0x7ef0 || a > 0x7eff) return;
    const int n = a & 15;
    if (n < 2) {
        chr2(n, (v & 0x7f) >> 1);
        if (nes.mapper == 207) ppu.nt[2 * n] = ppu.nt[2 * n + 1] = ppu.ciram + (v & 0x80 ? 0x400 : 0);
    } else if (n < 6) chr1(2 + n, v);
    else if (n < 8) { if (nes.mapper == 80) vh(!(v & 1)); }
    else if (n >= 10) prg8((n - 10) >> 1, v);
}
static void m80(void) { cart.wram_write = m80_write; }

static void m82_write(uint16_t a, uint8_t v)
{
    if (a < 0x7ef0 || a > 0x7eff) return;
    const int n = a & 15;
    if (n < 6) r[n] = v;
    else if (n == 6) { r[6] = v; vh(!(v & 1)); }
    else if (n >= 10 && n < 13) prg8(n - 10, v >> 2);
    const int c = r[6] & 2 ? 4 : 0;
    for (int i = 0; i < 2; i++) { chr1((2 * i) ^ c, r[i] & ~1); chr1((2 * i + 1) ^ c, r[i] | 1); }
    for (int i = 0; i < 4; i++) chr1((4 + i) ^ c, r[2 + i]);
}
static void m82(void) { memset(r, 0, 7); cart.wram_write = m82_write; }

// ==== Many games in one: mostly the address says which

static void both(bool wide, int n16) { if (wide) prg32(n16 >> 1); else { prg16(0, n16); prg16(1, n16); } }

LATCH(m15,
    const int n = v & 63; const bool h = v & 0x40;
    switch (a & 3) {
    case 0: prg16(0, n); prg16(1, n ^ 1); break;
    case 1: prg16(0, n); prg16(1, n | 7); break;
    case 2: for (int i = 0; i < 4; i++) prg8(i, 2 * n + (v >> 7)); break;
    case 3: prg16(0, n); prg16(1, n); break;
    }
    vh(h);)
LATCH(m58, (void)v; both(!(a & 0x40), a & 7); chr8(a >> 3 & 7); vh(a & 0x80);)
LATCH(m61, (void)v; both(!(a & 16), (a & 15) << 1 | (a >> 5 & 1)); vh(a & 0x80);)
LATCH(m62, both(!(a & 32), (a & 0x40) | (a >> 8 & 63)); chr8((a & 31) << 2 | (v & 3)); vh(a & 0x80);)
LATCH(m200, (void)v; both(false, a & 7); chr8(a & 7); vh(a & 8);)
LATCH(m201, (void)v; prg32(a & 3); chr8(a & 3);)
LATCH(m202, (void)v; both((a & 9) == 9, a >> 1 & 7); chr8(a >> 1 & 7); vh(a & 1);)
LATCH(m203, both(false, v >> 2 & 3); chr8(v & 3);)
LATCH(m212, (void)v; both(a & 0x4000, a & 7); chr8(a & 7); vh(a & 8);)
LATCH(m213, (void)v; prg32(a >> 1 & 3); chr8(a >> 3 & 7);)
LATCH(m225, (void)v; both(!(a & 0x1000), (a >> 6 & 63) | (a >> 8 & 0x40)); chr8((a & 63) | (a >> 8 & 0x40)); vh(a & 0x2000);)
LATCH(m227, (void)v;
    const int n = (a >> 2 & 31) | (a >> 3 & 32);
    if (a & 0x80) both(a & 1, n);
    else { prg16(0, a & 1 ? n & ~1 : n); prg16(1, a & 0x200 ? n | 7 : n & ~7); }
    vh(a & 2);)
LATCH(m229, (void)v; both(!(a & 30), a & 31); chr8(a & 255); vh(a & 32);)
LATCH(m231, (void)v; const int n = a & 30; prg16(0, n); prg16(1, n | (a >> 5 & 1)); vh(a & 0x80);)
LATCH(m233, both(!(v & 32), v & 31); static const uint8_t how[4] = { MIRROR_0, MIRROR_V, MIRROR_H, MIRROR_1 }; mirror(how[v >> 6]);)
LATCH(m228,
    int chip = a >> 11 & 3;
    if (chip == 3) chip = 2;
    both(!(a & 32), chip << 5 | (a >> 6 & 31));
    chr8((a & 15) << 2 | (v & 3));
    vh(a & 0x2000);)

static void m226_write(uint16_t a, uint8_t v)
{
    if (a < 0x8000) return;
    r[a & 1] = v;
    both(!(r[0] & 32), (r[0] & 31) | (r[0] >> 2 & 32) | (r[1] & 1) << 6);
    vh(!(r[0] & 0x40));
}
static void m226(void) { r[0] = r[1] = 0; cart.write = m226_write; m226_write(0x8000, 0); }

static void m60(void)           // the reset button goes on to the next
{
    const int n = nes.frames ? (r[40] + 1) & 3 : 0;
    r[40] = n;
    both(false, n);
    chr8(n);
}

static void m230_write(uint16_t a, uint8_t v)
{
    if (a < 0x8000) return;
    if (r[40]) { prg16(0, v & 7); return; }
    both(!(v & 32), 8 + (v & 31));
    vh(!(v & 0x40));
}
static void m230(void)          // and here between Contra and the rest
{
    r[40] = nes.frames ? !r[40] : 1;
    cart.write = m230_write;
    if (r[40]) { prg16(0, 0); prg16(1, 7); vh(false); }
    else m230_write(0x8000, 0);
}

static void m41_write(uint16_t a, uint8_t v)
{
    if (FITS(a, 0xf800, 0x6000)) { r[0] = a & 63; prg32(a & 7); vh(a & 32); }
    else if (a >= 0x8000 && r[0] & 4) r[1] = v & 3;
    chr8((r[0] >> 1 & 12) | r[1]);
}
static void m41(void) { r[0] = r[1] = 0; prg32(0); cart.write = cart.wram_write = m41_write; }

static void m46_write(uint16_t a, uint8_t v)
{
    if (FITS(a, 0xe000, 0x6000)) r[0] = v;
    else if (a >= 0x8000) r[1] = v;
    prg32((r[0] & 15) << 1 | (r[1] & 1));
    chr8((r[0] >> 4) << 3 | (r[1] >> 4 & 7));
}
static void m46(void) { r[0] = r[1] = 0; cart.write = cart.wram_write = m46_write; m46_write(0, 0); }

static int m234_read(uint16_t a)            // Maxi 15: what is read there also goes into the registers
{
    const uint8_t v = cart.prg[(((r[0] & 1 ? (r[0] & 14) | (r[1] & 1) : r[0] & 15) * 0x8000 + (a & 0x7fff)) % cart.prg_size)];
    if (a >= 0xff80) cart.write(a, v);
    return v;
}
static void m234_write(uint16_t a, uint8_t v)
{
    if (a >= 0xff80 && a < 0xffa0) {
        if (r[0] & 63) return;
        r[0] = (v & 0x40 ? (v & 14) | 1 : v & 15) | (v & 0xc0);
        r[2] = v;
        vh(v & 0x80);
    } else if (a >= 0xffe8 && a < 0xfff8) {
        r[1] = v;
    } else {
        return;
    }
    const bool nina = r[2] & 0x40;
    const int n = nina ? (r[2] & 14) | (r[1] & 1) : r[2] & 15;
    r[0] = (r[0] & 0xc0) | n;
    prg32(n);
    cpu_map[7] = NULL;
    chr8(nina ? (r[2] & 14) << 2 | (r[1] >> 4 & 7) : (r[2] & 15) << 2 | (r[1] >> 4 & 3));
}
static void m234(void) { memset(r, 0, 3); prg32(0); cpu_map[7] = NULL; cart.write = m234_write; cart.read = m234_read; }

// ==== Games from Famicom disks, put on cartridges

static void m40_write(uint16_t a, uint8_t v)
{
    after_clock();
    if (FITS(a, 0xe000, 0x8000)) { cart.irq_on = false; cart_irq_off(); }
    else if (FITS(a, 0xe000, 0xa000)) { cart.irq_on = true; cart.irq_n = 4096; }
    else if (a >= 0xe000) prg8(2, v & 7);
    after_clock();
}
static void m40(void) { prg_at_6000(6); prg8(0, 4); prg8(1, 5); prg8(2, 0); prg8(3, 7); cart.write = m40_write; cart.clock = after_clock; }

static void m42_clock(void)
{
    const int32_t n = passed();
    if (!cart.irq_on) { due_in(-1); return; }
    cart.irq_n = (cart.irq_n + n) & 0x7fff;
    if (cart.irq_n >= 0x6000) { cart_irq(); due_in(0x8000 - cart.irq_n); }
    else { cart_irq_off(); due_in(0x6000 - cart.irq_n); }
}
static void m42_write(uint16_t a, uint8_t v)
{
    if (a < 0x8000) return;
    if (a < 0xa000) { chr8(v & 15); return; }
    if (a < 0xe000) return;
    m42_clock();
    switch (a & 3) {
    case 0: prg_at_6000(v & 15); break;
    case 1: vh(v & 8); break;
    case 2: cart.irq_on = v & 2; if (!cart.irq_on) { cart.irq_n = 0; cart_irq_off(); } break;
    }
    m42_clock();
}
static void m42(void) { prg32(-1); prg_at_6000(0); cart.write = m42_write; cart.clock = m42_clock; }

static void m50_write(uint16_t a, uint8_t v)
{
    after_clock();
    if (FITS(a, 0xe160, 0x4020)) prg8(2, (v & 8) | (v & 1) << 2 | (v >> 1 & 3));
    else if (FITS(a, 0xe160, 0x4120)) { cart.irq_on = v & 1; cart.irq_n = 4096; if (!(v & 1)) cart_irq_off(); }
    after_clock();
}
static void m50(void) { prg_at_6000(15); prg8(0, 8); prg8(1, 9); prg8(2, 0); prg8(3, 11); cart.write = m50_write; cart.clock = after_clock; }

// ==== Others

static void m246_write(uint16_t a, uint8_t v)
{
    if (a < 0x6000 || a >= 0x6800) return;
    if (a & 4) chr2(a & 3, v);
    else prg8(a & 3, v);
}
static void m246(void) { cart.wram_write = m246_write; prg8(3, -1); }

static void m193_write(uint16_t a, uint8_t v)
{
    switch (a & 3) {
    case 0: chr4(0, v >> 2); break;
    case 1: chr2(2, v >> 1); break;
    case 2: chr2(3, v >> 1); break;
    case 3: prg8(0, v); break;
    }
}
static void m193(void) { prg32(-1); cart.wram_write = m193_write; }

// ==== Which is which

static const struct { uint16_t n; void (*start)(void); } mappers[] = {
    { 0, nrom }, { 1, mmc1 }, { 2, uxrom }, { 3, cnrom }, { 4, mmc3 }, { 5, mmc5_start }, { 7, axrom }, { 9, mmc2 }, { 10, mmc2 },
    { 11, color_dreams }, { 13, cprom }, { 15, m15 }, { 16, m16 }, { 18, m18 }, { 19, n163 }, { 21, vrc4 }, { 22, vrc4 },
    { 23, vrc4 }, { 24, vrc6 }, { 25, vrc4 }, { 26, vrc6 }, { 29, m29 }, { 30, m30_start }, { 32, m32 }, { 33, m33 }, { 34, m34 },
    { 37, mmc3_multi }, { 40, m40 }, { 41, m41 }, { 42, m42 }, { 44, m44 }, { 45, mmc3_multi }, { 46, m46 }, { 47, mmc3_multi },
    { 48, m33 }, { 49, mmc3_multi }, { 50, m50 }, { 52, mmc3_multi }, { 58, m58 }, { 60, m60 }, { 61, m61 }, { 62, m62 }, { 64, rambo },
    { 65, m65 }, { 66, gxrom }, { 67, m67 }, { 68, m68 }, { 69, fme7 }, { 70, bandai70 }, { 71, m71 }, { 72, m72 }, { 73, vrc3 },
    { 74, m119 }, { 75, vrc1 }, { 76, m206 }, { 78, m78_start }, { 79, m79 }, { 80, m80 }, { 82, m82 }, { 85, vrc7 }, { 86, m86 }, { 87, m87 },
    { 88, m206 }, { 89, m89 }, { 92, m72 }, { 93, m93 }, { 94, un1rom }, { 95, m206 }, { 97, m97 }, { 99, m99 }, { 101, m87 }, { 107, m107 },
    { 112, m112 }, { 113, m113 }, { 115, mmc3_multi }, { 118, m118 }, { 119, m119 }, { 133, m133 }, { 140, m140 }, { 144, color_dreams },
    { 146, m79 }, { 148, m148 }, { 151, vrc1 }, { 152, bandai70 }, { 153, m16 }, { 154, m206 }, { 155, mmc1 }, { 158, rambo }, { 159, m16 },
    { 180, m180 }, { 184, m184 }, { 185, m185 }, { 189, mmc3_multi }, { 191, m119 }, { 192, m119 }, { 193, m193 }, { 194, m119 },
    { 195, m119 }, { 200, m200 }, { 201, m201 }, { 202, m202 }, { 203, m203 }, { 206, m206 }, { 207, m80 }, { 210, n163 },
    { 212, m212 }, { 213, m213 }, { 225, m225 }, { 226, m226 }, { 227, m227 }, { 228, m228 }, { 229, m229 }, { 230, m230 },
    { 231, m231 }, { 232, m232 }, { 233, m233 }, { 234, m234 }, { 240, m240 }, { 241, m241 }, { 242, m242 }, { 245, m245 },
    { 246, m246 }, { 250, m250 }, { 255, m225 },
};

bool mapper_start(int n)        // n < 0: only asks for -n - 1
{
    const int want = n < 0 ? -n - 1 : n;
    for (unsigned i = 0; i < sizeof mappers / sizeof *mappers; i++)
        if (mappers[i].n == want) {
            if (n >= 0) mappers[i].start();
            return true;
        }
    return false;
}
