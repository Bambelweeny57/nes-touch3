// The picture chip (2C02, and the 2C07 of PAL consoles). It is behind the CPU, and catches up to the dot when the CPU
// touches it, when the cartridge changes something, or when it has something to say
#include "chips.h"
#include <math.h>

ppu_t ppu;

enum { NMI_ON = 0x80, TALL = 0x20, BG_HIGH = 0x10, OBJ_HIGH = 0x08, DOWN = 0x04,
       GREY = 1, BG_LEFT = 2, OBJ_LEFT = 4, BG_ON = 8, OBJ_ON = 16,
       VBLANK = 0x80, HIT = 0x40, TOO_MANY = 0x20 };
enum { PRE = -1 };                              // the line before the picture
enum { BEHIND = 0x20, FIRST = 0x40 };           // in obj, above the colour

static uint16_t rgb[8][64];                     // by emphasis and colour
static uint16_t colours[32];                    // what the palette's entries are now
static uint32_t spread[256][2], spread_back[256][2];    // a byte's bits as 8 pixels
static uint32_t bg_store[36 * 2], obj_store[66];
#define bg  ((uint8_t *)bg_store)               // the line's pixels, 0 to 15, from 8 left of fine x on
#define obj ((uint8_t *)obj_store)
static bool obj_used;
static uint8_t found[8][4];                     // the next line's sprites
static int found_n, overflow_dot;
static bool found_first;                        // sprite 0 is one of them
static int32_t set_vblank_pos;

// ---- Colours: the chip makes a square wave of the TV's colour signal; this is what a TV makes of it

static void make_colours(void)
{
    static const float low[4] = { 0.350f, 0.518f, 0.962f, 1.550f }, high[4] = { 1.094f, 1.506f, 1.962f, 1.962f };
    for (int e = 0; e < 8; e++)
        for (int c = 0; c < 64; c++) {
            const int hue = c & 15, level = hue < 14 ? c >> 4 : 1;
            const float lo = hue == 0 ? high[level] : low[level], hi = hue < 13 ? high[level] : low[level];
            float y = 0, i = 0, q = 0;
            for (int p = 0; p < 12; p++) {
                #define IN_PHASE(h) (((h) + p) % 12 < 6)
                float v = IN_PHASE(hue) ? hi : lo;
                if (hue < 14 && ((e & 1 && IN_PHASE(0)) || (e & 2 && IN_PHASE(4)) || (e & 4 && IN_PHASE(8)))) v *= 0.746f;
                v = (v - 0.518f) / (1.962f - 0.518f) / 12;
                y += v;
                i += v * cosf((float)M_PI * p / 6);
                q += v * sinf((float)M_PI * p / 6);
            }
            // Red, green and blue from the two parts of the colour signal: fitted to how the colours are known to look
            static const float to[3][2] = { { -0.316f, -2.652f }, { -0.617f, 1.066f }, { 2.566f, 0.438f } };
            int out[3];
            for (int k = 0; k < 3; k++) {
                const float v = y + to[k][0] * i + to[k][1] * q;
                out[k] = v <= 0 ? 0 : (int)(255 * v + 0.5f);
                if (out[k] > 255) out[k] = 255;
            }
            rgb[e][c] = (out[0] >> 3) << 11 | (out[1] >> 2) << 5 | out[2] >> 3;
        }
}

static void use_colours(void)
{
    const uint16_t *table = rgb[ppu.mask >> 5];
    // PAL has red and green the other way round
    if (nes.pal) table = rgb[(ppu.mask >> 7) << 2 | (ppu.mask >> 5 & 1) << 1 | (ppu.mask >> 6 & 1)];
    const uint8_t keep = ppu.mask & GREY ? 0x30 : 0x3f;
    for (int i = 0; i < 32; i++) colours[i] = table[ppu.pal[i & 3 ? i : 0] & keep];
}

void ppu_init(void)
{
    make_colours();
    for (int v = 0; v < 256; v++)
        for (int x = 0; x < 8; x++) {
            ((uint8_t *)spread[v])[x] = v >> (7 - x) & 1;
            ((uint8_t *)spread_back[v])[x] = v >> x & 1;
        }
}

void ppu_reset(bool pal)
{
    ppu.ctrl = ppu.mask = ppu.buffer = ppu.x = 0;
    ppu.w = ppu.odd = ppu.rendering = false;
    ppu.t = 0;
    ppu.pos = 0;
    ppu.base = 0;
    ppu.mul = pal ? 16 : 3;
    ppu.div = pal ? 5 : 1;
    ppu.lines = pal ? 312 : 262;
    ppu.nmi_line = 241;
    set_vblank_pos = -1;
    found_n = 0;
    obj_used = false;
    memset(bg_store, 0, sizeof bg_store);
    memset(obj_store, 0, sizeof obj_store);
    use_colours();
}

// ---- The bus of the picture's memory

static uint8_t bus_read(uint16_t a)
{
    a &= 0x3fff;
    if (a >= 0x2000) return ppu.nt[a >> 10 & 3][a & 0x3ff];
    const uint8_t v = ppu.chr[a >> 10][a & 0x3ff];
    if (ppu.latch) ppu.latch(a);
    return v;
}

static void bus_write(uint16_t a, uint8_t v)
{
    a &= 0x3fff;
    if (a >= 0x3f00) {
        ppu.pal[a & 31] = v & 0x3f;
        if (!(a & 3)) ppu.pal[(a & 31) ^ 16] = v & 0x3f;
        use_colours();
    } else if (a >= 0x2000) {
        if (!(ppu.nt_read_only >> (a >> 10 & 3) & 1)) ppu.nt[a >> 10 & 3][a & 0x3ff] = v;
    } else if (ppu.chr_writable >> (a >> 10) & 1) {
        ((uint8_t *)ppu.chr[a >> 10])[a & 0x3ff] = v;
    }
}

// ---- Drawing

static FAST void next_column(void)
{
    if ((ppu.v & 31) == 31) ppu.v = (ppu.v & ~31) ^ 0x400;
    else ppu.v++;
}

static FAST void next_row(void)
{
    uint16_t v = ppu.v;
    if ((v & 0x7000) != 0x7000) {
        v += 0x1000;
    } else {
        v &= ~0x7000;
        const int row = v >> 5 & 31;
        if (row == 29) v = (v & ~0x3e0) ^ 0x800;
        else if (row == 31) v &= ~0x3e0;
        else v += 0x20;
    }
    ppu.v = v;
}

// The next 8 pixels of the background, into this column (of 8 pixels) of bg
static FAST void fetch(int column)
{
    const uint16_t v = ppu.v;
    uint8_t lo, hi, attribute;
    if (ppu.mmc5) {
        mmc5_bg_tile(v, column, &lo, &hi, &attribute);
    } else {
        const uint8_t *nt = ppu.nt[v >> 10 & 3];
        const uint16_t a = (ppu.ctrl & BG_HIGH) << 8 | nt[v & 0x3ff] << 4 | v >> 12;
        attribute = nt[0x3c0 | (v >> 4 & 0x38) | (v >> 2 & 7)] >> ((v >> 4 & 4) | (v & 2)) & 3;
        const uint8_t *p = ppu.chr[a >> 10] + (a & 0x3ff);
        lo = p[0];
        hi = p[8];
        if (ppu.latch) ppu.latch(a | 8);
    }
    const uint32_t high = attribute * 0x04040404u;
    bg_store[2 * column] = spread[lo][0] | spread[hi][0] << 1 | high;
    bg_store[2 * column + 1] = spread[lo][1] | spread[hi][1] << 1 | high;
    next_column();
}

// Pixels x0 to x1 - 1 of this line
static FAST void draw(int line, int x0, int x1)
{
    uint16_t *out = ppu.out + line * NES_W;
    if (!ppu.rendering) {
        // Without a picture: the background colour, or the one the CPU's address points at
        const uint16_t c = (ppu.v & 0x3f00) == 0x3f00 && ppu.v & 3 ? colours[ppu.v & 31] : colours[0];
        for (int x = x0; x < x1; x++) out[x] = c;
        return;
    }
    const uint8_t *b = bg + ppu.x;
    const bool objects = obj_used && ppu.mask & OBJ_ON, ground = ppu.mask & BG_ON;
    if (!objects && ground && (x0 >= 8 || ppu.mask & BG_LEFT)) {
        for (int x = x0; x < x1; x++) out[x] = colours[b[x]];
        return;
    }
    for (int x = x0; x < x1; x++) {
        const uint8_t g = ground && (x >= 8 || ppu.mask & BG_LEFT) ? b[x] : 0;
        const uint8_t o = objects && (x >= 8 || ppu.mask & OBJ_LEFT) ? obj[x] : 0;
        if (o) {
            if (o & FIRST && g & 3 && x < 255) ppu.status |= HIT;
            out[x] = colours[g & 3 && o & BEHIND ? g : o & 31];
        } else {
            out[x] = colours[g];
        }
    }
}

// ---- Sprites

static FAST void find_sprites(int line)          // for the line after this one
{
    const int tall = ppu.ctrl & TALL ? 16 : 8;
    int n = 0, dot = 65;
    found_n = 0;
    found_first = false;
    overflow_dot = 0;
    for (; n < 64 && found_n < 8; n++) {
        if ((unsigned)(line - ppu.oam[4 * n]) >= (unsigned)tall) {
            dot += 2;
            continue;
        }
        if (n == 0) found_first = true;
        memcpy(found[found_n++], &ppu.oam[4 * n], 4);
        dot += 8;
    }
    // Looking for a ninth it goes wrong, and takes other bytes than the first for the height
    for (int m = 0; n < 64; n++, m = (m + 1) & 3, dot += 2)
        if ((unsigned)(line - ppu.oam[4 * n + m]) < (unsigned)tall) {
            overflow_dot = dot + 1;
            break;
        }
}

static FAST uint16_t sprite_address(int line, const uint8_t *s)
{
    int y = line - s[0];
    if (ppu.ctrl & TALL) {
        if (s[2] & 0x80) y = 15 - y;
        return (s[1] & 1) << 12 | (s[1] & 0xfe) << 4 | (y & 8) << 1 | (y & 7);
    }
    if (s[2] & 0x80) y = 7 - y;
    return (ppu.ctrl & OBJ_HIGH) << 9 | s[1] << 4 | y;
}

static FAST void load_sprites(int line)
{
    if (obj_used) memset(obj_store, 0, sizeof obj_store);
    obj_used = found_n > 0;
    if (ppu.mmc5) mmc5_sprites(true);
    for (int i = found_n; i--;) {               // the first ones over the later ones
        const uint8_t *s = found[i];
        const uint16_t a = sprite_address(line, s);
        const uint8_t *p = ppu.chr[a >> 10] + (a & 0x3ff);
        const uint32_t (*pixels)[2] = (const uint32_t (*)[2])(s[2] & 0x40 ? spread_back : spread);
        const uint32_t w[2] = { pixels[p[0]][0] | pixels[p[8]][0] << 1, pixels[p[0]][1] | pixels[p[8]][1] << 1 };
        const uint8_t look = 0x10 | (s[2] & 3) << 2 | (s[2] & 0x20) | (i == 0 && found_first ? FIRST : 0);
        for (int x = 0; x < 8; x++)
            if (((const uint8_t *)w)[x]) obj[s[3] + x] = look | ((const uint8_t *)w)[x];
    }
    if (ppu.latch) {
        for (int i = 0; i < found_n; i++) ppu.latch(sprite_address(line, found[i]) | 8);
    }
    if (ppu.mmc5) mmc5_sprites(false);
}

enum { A12_OBJ = 261, A12_BG = 325, A12_FIRST = 5 };

// When in this line does A12 go up, after being low for long? 0: never. The MMC3 counts these
static int a12_dot(void)
{
    const bool ground = ppu.ctrl & BG_HIGH;
    if (!(ppu.ctrl & TALL)) return ppu.ctrl & OBJ_HIGH ? (ground ? 0 : A12_OBJ) : (ground ? A12_BG : 0);
    bool low = !ground;
    for (int i = 0; i < 8; i++) {               // the slots not used read tile ff
        const bool high = i >= found_n || found[i][1] & 1;
        if (high && low) return A12_OBJ + 8 * i;
        low = !high;
    }
    return low && ground ? A12_BG : 0;
}

// ---- Time

static FAST void run_line(int line, int d0, int d1)      // dots d0 to d1 - 1
{
    #define AT(d) (d0 <= (d) && (d) < d1)
    const bool visible = line >= 0;
    if (visible && ppu.mmc5 && AT(4)) cart.line(line, 4);
    int from = d0 > 1 ? d0 : 1, to = d1 < 257 ? d1 : 257;
    if (!ppu.rendering) {
        if (visible && from < to) draw(line, from - 1, to - 1);
        if (AT(257)) {
            if (obj_used) memset(obj_store, 0, sizeof obj_store);
            obj_used = false;
            found_n = 0;
        }
        return;
    }
    if (visible && AT(65)) find_sprites(line);
    while (from < to) {
        int end = ((from - 1) | 7) + 2;         // after the last dot of this tile
        const bool whole = end <= to;
        if (!whole) end = to;
        if (visible) draw(line, from - 1, end - 1);
        if (whole) fetch((end - 9) / 8 + 2);
        from = end;
    }
    if (visible && overflow_dot && AT(overflow_dot)) ppu.status |= TOO_MANY;
    if (AT(256)) next_row();
    if (AT(257)) {
        ppu.v = (ppu.v & ~0x41f) | (ppu.t & 0x41f);
        ppu.oam_a = 0;
        if (!visible) found_n = 0;
        load_sprites(line);
    }
    // A12 was low since the last picture: the first background tile
    if (!visible && ppu.line_irq && !ppu.mmc5 && AT(A12_FIRST) && ppu.ctrl & BG_HIGH && cart.a12_low_t != CPU_NEVER) cart.line(line, A12_FIRST);
    if (ppu.line_irq && !ppu.mmc5 && d1 > 250) {
        const int d = a12_dot();
        if (d && AT(d)) cart.line(line, d);
    }
    if (!visible && d0 < 305 && d1 > 280) ppu.v = (ppu.v & ~0x7be0) | (ppu.t & 0x7be0);
    if (AT(328)) fetch(0);
    if (AT(336)) fetch(1);
}

static void set_vblank(int32_t pos)
{
    set_vblank_pos = pos;
    ppu.status |= VBLANK;
    if (ppu.ctrl & NMI_ON) cpu.nmi_t = ppu_t_of(pos - NMI_EARLY);
}

FAST void ppu_run(int32_t to)
{
    while (ppu.pos < to) {
        const int line = ppu.pos / LINE_DOTS, dot = ppu.pos - line * LINE_DOTS, last = ppu.lines - 1;
        // NTSC: every other frame is a dot shorter, if there is a picture
        const int length = line == last && !nes.pal && ppu.odd && ppu.rendering && dot < LINE_DOTS - 1 ? LINE_DOTS - 1 : LINE_DOTS;
        const int n = length - dot < to - ppu.pos ? length - dot : to - ppu.pos;
        if (line < NES_H) {
            run_line(line, dot, dot + n);
        } else if (line == NES_H) {
            if (!dot && ppu.rendering) cart_address(ppu.v);         // the bus is idle: the address stands on it
        } else if (line == ppu.nmi_line) {
            if (dot <= 1 && dot + n > 1) set_vblank(line * LINE_DOTS + 1);
        } else if (line == last) {
            if (dot <= 1 && dot + n > 1) ppu.status &= ~(VBLANK | HIT | TOO_MANY);
            run_line(PRE, dot, dot + n);
        }
        ppu.pos += n;
        if (line == last && dot + n == length) {
            const int all = ppu.pos;
            ppu.pos = 0;
            ppu.base -= all * ppu.div;
            to -= all;
            ppu.odd = !ppu.odd;
            set_vblank_pos = -1;
        }
    }
}

int32_t ppu_t_of(int32_t pos)
{
    // The first t with pos_at(t) > pos
    const int64_t v = (int64_t)(pos + 1) * ppu.div - ppu.base;
    return (int32_t)((v + ppu.mul - 1) / ppu.mul);
}

int32_t ppu_next_event(void)
{
    const int nmi = ppu.nmi_line * LINE_DOTS + 1, all = ppu.lines * LINE_DOTS;
    int32_t next = ppu.pos <= nmi ? nmi : all + nmi;
    if (ppu.line_irq) {
        const int line = ppu.pos / LINE_DOTS, dot = ppu.pos % LINE_DOTS;
        int at = 0;
        if (line < NES_H || line == ppu.lines - 1) {
            if (ppu.mmc5) at = dot <= 4 ? 4 : LINE_DOTS + 4;
            else at = dot <= A12_FIRST ? A12_FIRST : dot <= A12_OBJ ? A12_OBJ : dot <= A12_BG ? A12_BG : LINE_DOTS + A12_FIRST;
            at += line * LINE_DOTS;
        } else {
            at = (ppu.lines - 1) * LINE_DOTS + (ppu.mmc5 ? LINE_DOTS + 4 : A12_FIRST);
        }
        if (at < next) next = at;
    }
    return ppu_t_of(next - NMI_EARLY);
}

void ppu_rebase(int32_t t0) { ppu.base += t0 * ppu.mul; }

bool ppu_light(int x, int y)
{
    ppu_sync();
    const int line = ppu.pos / LINE_DOTS;
    if (x < 0 || y < 0 || x >= NES_W || y >= NES_H) return false;
    // The picture tube is bright for some lines after it was drawn there
    for (int j = y - 3; j <= y + 3; j++) {
        if (j < 0 || j >= NES_H || j >= line || line - j > 22 || line >= NES_H + 1) continue;
        for (int i = x - 3; i <= x + 3; i++) {
            if (i < 0 || i >= NES_W) continue;
            const uint16_t c = ppu.out[j * NES_W + i];
            if ((c >> 11) * 2 + (c >> 5 & 63) * 2 + (c & 31) > 150) return true;
        }
    }
    return false;
}

// ---- The CPU's side

static bool busy(void)          // fetching for the picture now?
{
    const int line = ppu.pos / LINE_DOTS;
    return ppu.rendering && (line < NES_H || line == ppu.lines - 1);
}

static void after_data(void)
{
    if (busy()) {               // it moves both ways at once then
        next_column();
        next_row();
    } else {
        ppu.v += ppu.ctrl & DOWN ? 32 : 1;
        cart_address(ppu.v);
    }
}

uint8_t ppu_read(int reg)
{
    ppu_sync();
    switch (reg) {
    case 2: {
        uint8_t v = ppu.status;
        const int32_t since = ppu.pos - set_vblank_pos;
        // Right when the flag comes: it is lost, and the NMI with it; a little later only the NMI is
        if (set_vblank_pos >= 0 && since >= 0 && since <= 2 && v & VBLANK && cpu.nmi_t != CPU_NEVER) cpu.nmi_t = CPU_NEVER;
        if (ppu.pos == ppu.nmi_line * LINE_DOTS + 1) {
            ppu.pos++;          // it does not get set
            set_vblank_pos = -1;
        }
        ppu.status &= ~VBLANK;
        ppu.w = false;
        return ppu.bus = (v & 0xe0) | (ppu.bus & 0x1f);
    }
    case 4: {
        const int dot = ppu.pos % LINE_DOTS;
        if (busy() && dot >= 1 && dot <= 64) return ppu.bus = 0xff;
        return ppu.bus = ppu.oam[ppu.oam_a] & ((ppu.oam_a & 3) == 2 ? 0xe3 : 0xff);
    }
    case 7: {
        const uint16_t a = ppu.v & 0x3fff;
        cart_address(a);
        uint8_t v = ppu.buffer;
        ppu.buffer = bus_read(a);
        if (a >= 0x3f00) v = (ppu.pal[a & 31] & (ppu.mask & GREY ? 0x30 : 0x3f)) | (ppu.bus & 0xc0);
        after_data();
        return ppu.bus = v;
    }
    }
    return ppu.bus;
}

void ppu_write(int reg, uint8_t v)
{
    ppu_run(ppu_pos_at(cpu.t) + (reg < 2));           // these two count a dot later
    ppu.bus = v;
    switch (reg) {
    case 0: {
        const uint8_t was = ppu.ctrl;
        ppu.ctrl = v;
        ppu.t = (ppu.t & ~0xc00) | (v & 3) << 10;
        if (v & NMI_ON && !(was & NMI_ON) && ppu.status & VBLANK) cpu.nmi_t = cpu.t;
        if (!(v & NMI_ON) && cpu.nmi_t != CPU_NEVER && ppu.pos - set_vblank_pos <= 3) cpu.nmi_t = CPU_NEVER;
        break;
    }
    case 1:
        ppu.mask = v;
        if (busy() && !(v & (BG_ON | OBJ_ON))) cart_address(ppu.v);
        ppu.rendering = v & (BG_ON | OBJ_ON);
        use_colours();
        break;
    case 3: ppu.oam_a = v; break;
    case 4:
        if (busy()) ppu.oam_a += 4;
        else ppu.oam[ppu.oam_a++] = v;
        break;
    case 5:
        if (!ppu.w) {
            ppu.t = (ppu.t & ~31) | v >> 3;
            ppu.x = v & 7;
        } else {
            ppu.t = (ppu.t & ~0x73e0) | (v & 7) << 12 | (v & 0xf8) << 2;
        }
        ppu.w = !ppu.w;
        break;
    case 6:
        if (!ppu.w) {
            ppu.t = (ppu.t & 0xff) | (v & 0x3f) << 8;
        } else {
            ppu.t = (ppu.t & 0xff00) | v;
            ppu.v = ppu.t;
            if (!busy()) cart_address(ppu.v);
        }
        ppu.w = !ppu.w;
        break;
    case 7: {
        const uint16_t a = ppu.v;
        cart_address(a);
        bus_write(a, v);
        after_data();
        break;
    }
    }
    nes_schedule();
}
