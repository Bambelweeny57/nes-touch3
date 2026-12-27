// MMC5: Nintendo's largest mapper (Castlevania 3). Its own name table and attribute memory, other CHR banks for the
// sprites, a multiplier, line interrupts, and more sound
#include "chips.h"

static struct {
    uint8_t prg_mode, chr_mode, protect[2], ex_mode, tables, fill, fill_colour, prg[5], wram;
    uint16_t chr[12];
    uint8_t high;               // CHR bits 8 and 9
    bool last_bg;               // which set of CHR registers was written last
    uint8_t split, split_scroll, split_bank, irq_line, a, b;
    bool irq_on, pending, in_frame;
    int line;
    uint8_t ex[1024];
    uint8_t fill_table[1024], empty[1024];
} m;
static const uint8_t *sets[2][8];       // the CHR banks for sprites and for the background
static uint32_t chr_unit;               // how many 4 KB banks there are

static const uint8_t *chr_at(int n) { return cart.chr_is_ram ? cart.chr_ram + (n * 0x400) % cart.chr_ram_size : cart.chr_rom + ((uint32_t)n * 0x400) % cart.chr_rom_size; }

static void use_set(int s) { memcpy(ppu.chr, sets[s], sizeof sets[s]); }

static void use_chr(void)
{
    const int per = 8 >> m.chr_mode;            // 1 KB banks for one register
    for (int i = 0; i < 8; i++) {
        const int last = i / per * per + per - 1;
        sets[0][i] = chr_at(m.chr[last] * per + i % per);
        sets[1][i] = chr_at(m.chr[8 + (last & 3)] * per + i % per);
    }
    // With 8 x 8 sprites there is only one set
    use_set(ppu.ctrl & 0x20 ? 1 : m.last_bg);
}

static void use_prg_at(int slot, int v)         // slot 0: 0x8000. Bit 7: ROM
{
    if (v & 0x80 || slot == 3) prg8(slot, v & 0x7f);
    else cpu_map[4 + slot] = cart.wram + (v & 7) * 0x2000;
}

static void use_prg(void)
{
    wram8(m.prg[0] & 7);
    const uint8_t *p = m.prg;
    switch (m.prg_mode) {
    case 0: for (int i = 0; i < 4; i++) use_prg_at(i, 0x80 | (p[4] & ~3) | i); break;
    case 1: for (int i = 0; i < 2; i++) { use_prg_at(i, (p[2] & ~1) | i); use_prg_at(2 + i, 0x80 | (p[4] & ~1) | i); } break;
    case 2: for (int i = 0; i < 2; i++) use_prg_at(i, (p[2] & ~1) | i); use_prg_at(2, p[3]); use_prg_at(3, p[4]); break;
    case 3: for (int i = 0; i < 4; i++) use_prg_at(i, p[1 + i]); break;
    }
}

static void use_tables(void)
{
    ppu.nt_read_only = 0;
    for (int i = 0; i < 4; i++) {
        const int n = m.tables >> 2 * i & 3;
        ppu.nt[i] = n < 2 ? ppu.ciram + 0x400 * n : n == 3 ? m.fill_table : m.ex_mode < 2 ? m.ex : m.empty;
        if (n == 3 || (n == 2 && m.ex_mode >= 2)) ppu.nt_read_only |= 1 << i;
    }
}

static void write(uint16_t a, uint8_t v)
{
    if (a >= 0x8000) {                          // RAM may be there
        const int slot = a >> 13;
        if (slot < 7 && cpu_map[slot] >= cart.wram && cpu_map[slot] < cart.wram + NES_WRAM && !cart.wram_locked) {
            cpu_map[slot][a & 0x1fff] = v;
            if (nes.battery) nes.battery_dirty = true;
        }
        return;
    }
    if (a >= 0x5c00 && a < 0x6000) {
        if (m.ex_mode == 3) return;
        m.ex[a & 0x3ff] = m.ex_mode < 2 && !(m.in_frame && ppu.rendering) ? 0 : v;
        if (m.ex_mode < 2 || m.ex_mode == 2) m.ex[a & 0x3ff] = v;
        return;
    }
    if (a <= 0x5015 && a >= 0x5000) { sound_mmc5_write(a & 31, v); return; }
    switch (a) {
    case 0x5100: m.prg_mode = v & 3; use_prg(); break;
    case 0x5101: m.chr_mode = v & 3; use_chr(); break;
    case 0x5102: case 0x5103:
        m.protect[a & 1] = v & 3;
        cart.wram_locked = m.protect[0] != 2 || m.protect[1] != 1;
        break;
    case 0x5104: m.ex_mode = v & 3; use_tables(); break;
    case 0x5105: m.tables = v; use_tables(); break;
    case 0x5106: m.fill = v; memset(m.fill_table, v, 0x3c0); break;
    case 0x5107: m.fill_colour = v & 3; memset(m.fill_table + 0x3c0, m.fill_colour * 0x55, 0x40); break;
    case 0x5113: case 0x5114: case 0x5115: case 0x5116: case 0x5117: m.prg[a - 0x5113] = v; use_prg(); break;
    case 0x5130: m.high = v & 3; break;
    case 0x5200: m.split = v; break;
    case 0x5201: m.split_scroll = v; break;
    case 0x5202: m.split_bank = v; break;
    case 0x5203: m.irq_line = v; break;
    case 0x5204:
        m.irq_on = v & 0x80;
        if (m.irq_on && m.pending) cart_irq();
        else cart_irq_off();
        break;
    case 0x5205: m.a = v; break;
    case 0x5206: m.b = v; break;
    default:
        if (a >= 0x5120 && a < 0x512c) {
            m.chr[a - 0x5120] = v | m.high << 8;
            m.last_bg = a >= 0x5128;
            use_chr();
        }
    }
}

static int read(uint16_t a)
{
    if (a >= 0x5c00 && a < 0x6000) return m.ex_mode >= 2 ? m.ex[a & 0x3ff] : -1;
    switch (a) {
    case 0x5204: {
        ppu_sync();
        const int line = ppu.pos / LINE_DOTS;
        if (line >= NES_H || !ppu.rendering) m.in_frame = false;
        const uint8_t v = m.pending << 7 | m.in_frame << 6;
        m.pending = false;
        cart_irq_off();
        return v;
    }
    case 0x5205: return m.a * m.b & 0xff;
    case 0x5206: return m.a * m.b >> 8;
    }
    return -1;
}

static void at_line(int line, int dot)
{
    m.line = line;
    if (!ppu.rendering) {
        m.in_frame = false;
        return;
    }
    if (line == 0) {
        m.in_frame = true;
        m.pending = false;
        cart_irq_off();
        return;
    }
    if (line != m.irq_line) return;
    m.pending = true;
    if (m.irq_on) cpu_irq(&cpu, IRQ_CART, ppu_t_of(line * LINE_DOTS + dot));
}

void mmc5_sprites(bool on)
{
    if (ppu.ctrl & 0x20) use_set(on ? 0 : 1);
    else use_set(m.last_bg);
}

FAST void mmc5_bg_tile(uint16_t v, int column, uint8_t *lo, uint8_t *hi, uint8_t *attribute)
{
    if (m.split & 0x80 && m.ex_mode < 2) {      // part of the screen shows the extra memory, scrolled by itself
        const int edge = m.split & 31;
        if (m.split & 0x40 ? column >= edge : column < edge) {
            const int line = m.line + (column < 2 && ppu.pos % LINE_DOTS > 300);
            int y = m.split_scroll + line;
            if (y >= 240) y -= 240;
            const int row = y >> 3 & 31, x = column & 31;
            const uint8_t *p = chr_at(m.split_bank * 4) + m.ex[row * 32 + x] * 16 + (y & 7);
            *lo = p[0];
            *hi = p[8];
            *attribute = m.ex[0x3c0 | row >> 2 << 3 | x >> 2] >> ((row & 2) << 1 | (x & 2)) & 3;
            return;
        }
    }
    const uint8_t *nt = ppu.nt[v >> 10 & 3];
    const int tile = nt[v & 0x3ff];
    if (m.ex_mode == 1) {                       // each tile with its own colours and bank
        const uint8_t e = m.ex[v & 0x3ff];
        const uint32_t bank = ((e & 63) | m.high << 6) % chr_unit;
        const uint8_t *p = (cart.chr_is_ram ? cart.chr_ram : cart.chr_rom) + bank * 0x1000 + tile * 16 + (v >> 12);
        *lo = p[0];
        *hi = p[8];
        *attribute = e >> 6;
        return;
    }
    const uint16_t a = (ppu.ctrl & 16) << 8 | tile << 4 | v >> 12;
    const uint8_t *p = ppu.chr[a >> 10] + (a & 0x3ff);
    *lo = p[0];
    *hi = p[8];
    *attribute = nt[0x3c0 | (v >> 4 & 0x38) | (v >> 2 & 7)] >> ((v >> 4 & 4) | (v & 2)) & 3;
}

void mmc5_start(void)
{
    memset(&m, 0, sizeof m);
    m.prg_mode = m.chr_mode = 3;
    m.prg[4] = 0xff;
    m.prg[1] = m.prg[2] = m.prg[3] = 0xff;
    chr_unit = (cart.chr_is_ram ? cart.chr_ram_size : cart.chr_rom_size) / 0x1000;
    if (!chr_unit) chr_unit = 1;
    cart.write = write;
    cart.read = read;
    cart.line = at_line;
    cart.wram_locked = true;
    ppu.line_irq = ppu.mmc5 = true;
    use_prg();
    use_chr();
    use_tables();
    sound_mmc5();
}
