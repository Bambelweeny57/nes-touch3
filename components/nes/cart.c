// The cartridge file, and what every mapper needs: banks, name tables, the memory with the battery
#include "chips.h"
#include <ctype.h>

cart_t cart;

static uint8_t *bank(const uint8_t *from, uint32_t size, int unit, int n)
{
    const int count = size / unit;
    if (!count) return (uint8_t *)from;             // smaller than one bank
    n %= count;
    return (uint8_t *)from + (n < 0 ? n + count : n) * unit;
}

void prg8(int slot, int n) { cpu_map[4 + slot] = bank(cart.prg, cart.prg_size, 0x2000, n); }
void prg16(int slot, int n) { prg8(2 * slot, 2 * n); prg8(2 * slot + 1, 2 * n + 1); }
void prg32(int n) { for (int i = 0; i < 4; i++) prg8(i, 4 * n + i); }
void prg_at_6000(int n) { cart.wram_on = false; cpu_map[3] = bank(cart.prg, cart.prg_size, 0x2000, n); }

void wram8(int n)
{
    n &= NES_WRAM / 0x2000 - 1;
    cart.wram_on = true;
    cpu_map[3] = cart.wram + n * 0x2000;
    if (nes.battery && (n + 1) * 0x2000 > nes.battery_size) nes.battery_size = (n + 1) * 0x2000;
}

void chr1(int slot, int n)
{
    if (cart.chr_is_ram) {
        ppu.chr[slot] = bank(cart.chr_ram, cart.chr_ram_size, 0x400, n);
        ppu.chr_writable |= 1 << slot;
    } else {
        ppu.chr[slot] = bank(cart.chr_rom, cart.chr_rom_size, 0x400, n);
        ppu.chr_writable &= ~(1 << slot);
    }
}
void chr2(int slot, int n) { chr1(2 * slot, 2 * n); chr1(2 * slot + 1, 2 * n + 1); }
void chr4(int slot, int n) { for (int i = 0; i < 4; i++) chr1(4 * slot + i, 4 * n + i); }
void chr8(int n) { for (int i = 0; i < 8; i++) chr1(i, 8 * n + i); }

void mirror(int how)
{
    static const uint8_t tables[5][4] = { { 0, 1, 0, 1 }, { 0, 0, 1, 1 }, { 0, 0, 0, 0 }, { 1, 1, 1, 1 }, { 0, 1, 2, 3 } };
    if (cart.four_screens) how = MIRROR_4;
    for (int i = 0; i < 4; i++) {
        const int n = tables[how][i];
        ppu.nt[i] = n < 2 ? ppu.ciram + 0x400 * n : cart.extra_nt + 0x400 * (n - 2);
    }
    ppu.nt_read_only = 0;
}

uint8_t cart_read(uint16_t a)
{
    if (cpu_map[a >> 13]) return cpu_map[a >> 13][a & 0x1fff];
    const int v = cart.read ? cart.read(a) : -1;
    return v < 0 ? a >> 8 : v;
}

FAST void cart_write(uint16_t a, uint8_t v)
{
    if (a >= 0x6000 && a < 0x8000) {
        if (cart.wram_write) {
            ppu_sync();
            cart.wram_write(a, v);
            nes_schedule();
        }
        if (!cart.wram_on || cart.wram_locked || !cpu_map[3]) return;
        uint8_t *p = &cpu_map[3][a & 0x1fff];
        if (nes.battery && *p != v) nes.battery_dirty = true;
        *p = v;
        return;
    }
    if (!cart.write || (a < 0x4020 && nes.mapper != 99)) return;
    ppu_sync();
    cart.write(a, v);
    nes_schedule();
}

FAST void cart_address(uint16_t v)
{
    if (!cart.a12) return;
    if (!(v & 0x1000)) {
        if (cart.a12_low_t == CPU_NEVER) cart.a12_low_t = cpu.t;
    } else {
        if (cart.a12_low_t != CPU_NEVER && cpu.t - cart.a12_low_t >= 3) cart.a12();
        cart.a12_low_t = CPU_NEVER;
    }
}

void cart_rebase(int32_t t0)
{
    if (cart.irq_at != CPU_NEVER) cart.irq_at -= t0;
    cart.irq_t -= t0;
    cart.written_t -= t0;
    if (cart.a12_low_t != CPU_NEVER) cart.a12_low_t -= t0;
}

void cart_reset(void)
{
    // What the mapper sets again; the file and the memory stay
    cart.irq_at = CPU_NEVER;
    cart.irq_t = 0;
    cart.irq_n = cart.irq_reload = cart.irq_scale = 0;
    cart.irq_on = cart.irq_again = false;
    cart.written_t = -10;
    cart.a12_low_t = 0;
    cart.write = NULL;
    cart.read = NULL;
    cart.line = NULL;
    cart.clock = NULL;
    cart.a12 = NULL;
    cart.wram_write = NULL;
    cart.wram_locked = false;
    cart.chr_is_ram = !cart.chr_rom_size;
    ppu.latch = NULL;
    ppu.line_irq = ppu.mmc5 = false;
    channels_n = CH_EXTRA;
    extra_step = NULL;
    memset(cpu_map, 0, sizeof cpu_map);
    wram8(0);
    prg16(0, 0);
    prg16(1, -1);
    chr8(0);
    mirror(cart.vertical ? MIRROR_V : MIRROR_H);
    mapper_start(nes.mapper);
}

static bool has(const char *name, const char *word)
{
    if (!name) return false;
    for (const size_t n = strlen(word); *name; name++) {
        size_t i = 0;
        while (i < n && tolower((unsigned char)name[i]) == word[i]) i++;
        if (i == n) return true;
    }
    return false;
}

const char *cart_insert(const uint8_t *file, size_t size, nes_region_t region, const char *name)
{
    if (size < 16 || memcmp(file, "NES\x1a", 4)) return "That is not a NES game";
    const uint8_t *h = file;
    const bool nes2 = (h[7] & 12) == 8;
    int n = h[6] >> 4;
    // Old files have a tool's name in the last bytes, and that is no part of the mapper's number
    if (nes2 || !(h[12] | h[13] | h[14] | h[15])) n |= h[7] & 0xf0;
    uint32_t prg = h[4] * 0x4000, chr = h[5] * 0x2000, chr_ram = 0x2000;
    if (nes2) {
        n |= (h[8] & 15) << 8;
        if ((h[9] & 15) == 15 || h[9] >> 4 == 15) return "That file has an odd size";
        prg |= (h[9] & 15) << 22;
        chr |= (uint32_t)(h[9] >> 4) << 21;
        const int ram = (h[11] & 15) > h[11] >> 4 ? h[11] & 15 : h[11] >> 4;
        if (ram) chr_ram = 64 << ram;
    }
    const uint8_t *data = file + 16 + (h[6] & 4 ? 512 : 0);
    if (data >= file + size) return "That file is cut off";
    const uint32_t there = file + size - data;
    if (!prg) prg = 256 * 0x4000;                   // that many are written as 0
    if (prg > there) prg = there & ~0x1fff;
    if (!prg) return "That file is cut off";
    if (prg + chr > there) chr = (there - prg) & ~0x3ff;

    if (nes.battery) nes.battery = NULL;
    const nes_memory_t keep = { cart.wram, cart.chr_ram };
    memset(&cart, 0, sizeof cart);
    cart.wram = keep.wram;
    cart.chr_ram = keep.vram;
    cart.prg = data;
    cart.prg_size = prg;
    cart.chr_rom = data + prg;
    cart.chr_rom_size = chr;
    cart.chr_ram_size = chr_ram;
    if (n == 13) cart.chr_ram_size = 0x4000;
    if ((n == 45 || n == 176 || n == 30) && !chr) cart.chr_ram_size = 0x8000;
    if (cart.chr_ram_size > 0xc000) cart.chr_ram_size = 0x8000;
    cart.extra_nt = cart.chr_ram + 0xf000;
    cart.four_screens = h[6] & 8;
    cart.vertical = h[6] & 1;
    cart.submapper = nes2 ? h[8] >> 4 : 0;
    cart.nes2 = nes2;
    memset(cart.wram, 0, NES_WRAM);
    memset(cart.chr_ram, 0, 0x10000);
    if (h[6] & 4) memcpy(cart.wram + 0x1000, file + 16, 512);       // a trainer
    nes.mapper = n;
    nes.vs = n == 99 || n == 151 || ((nes2 || n > 15) && (h[7] & 3) == 1);
    nes.battery = h[6] & 2 ? cart.wram : NULL;
    nes.battery_size = nes.battery ? 0x2000 : 0;
    nes.battery_dirty = false;
    // The header seldom tells; the usual names do
    bool pal = nes2 ? (h[12] & 3) == 1 : has(name, "(e)") || has(name, "(europe") || has(name, "(a)") || has(name, "(australia") || has(name, "(pal)")
               || has(name, "(g)") || has(name, "(germany") || has(name, "(f)") || has(name, "(france") || has(name, "(sw)") || has(name, "(sweden")
               || has(name, "(i)") || has(name, "(italy") || has(name, "(s)") || has(name, "(spain") || has(name, "(uk)");
    if (region != REGION_AUTO) pal = region == REGION_PAL;
    nes.pal = pal;
    if (mapper_start(-n - 1)) return NULL;          // only asks
    static char why[48];
    const char digits[] = { '0' + n / 1000 % 10, '0' + n / 100 % 10, '0' + n / 10 % 10, '0' + n % 10, 0 };
    strcpy(why, "Its cartridge type is not known: ");
    strcat(why, digits + (n < 10 ? 3 : n < 100 ? 2 : n < 1000 ? 1 : 0));
    return why;
}
