// The sound chips in some Famicom cartridges. Each uses channels from CH_EXTRA on: see apu.c
#include "chips.h"
#include <math.h>

#define C(n) channels[CH_EXTRA + (n)]

static void quiet(int n) { C(n).next = CPU_NEVER; C(n).level = 0; }
static void begin(int n, void (*step)(int))
{
    for (int i = 0; i < n; i++) quiet(i);
    channels_n = CH_EXTRA + n;
    extra_step = step;
}
static void later(int n, int period) { if (C(n).next == CPU_NEVER) C(n).next = cpu.t + period; }

// ---- Konami VRC6: two pulses with 16 steps, and a saw

static struct { uint8_t regs[12]; uint8_t step[3], sum; } v6;
enum { VRC6_LOUD = 230 };

static int v6_period(int n)
{
    const uint8_t *reg = &v6.regs[4 * n];
    const int p = (reg[1] | (reg[2] & 15) << 8) >> (v6.regs[3] & 4 ? 8 : v6.regs[3] & 2 ? 4 : 0);
    return p + 1;
}
static void v6_level(int n)
{
    const uint8_t a = v6.regs[4 * n];
    if (n == 2) C(2).level = (v6.sum >> 3) * VRC6_LOUD;
    else C(n).level = (a & 0x80 || v6.step[n] <= (a >> 4 & 7) ? a & 15 : 0) * VRC6_LOUD;
}
static void v6_step(int ch)
{
    const int n = ch - CH_EXTRA;
    if (n < 2) {
        v6.step[n] = (v6.step[n] + 1) & 15;
        C(n).next += v6_period(n);
    } else {
        v6.step[2] = (v6.step[2] + 1) % 7;
        v6.sum = v6.step[2] ? v6.sum + (v6.regs[8] & 63) : 0;
        C(2).next += 2 * v6_period(2);
    }
    v6_level(n);
}
void sound_vrc6(void) { memset(&v6, 0, sizeof v6); begin(3, v6_step); }
void sound_vrc6_write(int reg, uint8_t v)
{
    apu_run(cpu.t);
    v6.regs[reg] = v;
    if (reg == 3) return;
    const int n = reg >> 2;
    if (!(v6.regs[4 * n + 2] & 0x80) || v6.regs[3] & 1) {
        v6.step[n] = 0;
        v6.sum = 0;
        quiet(n);
        return;
    }
    later(n, v6_period(n));
    v6_level(n);
}

// ---- Sunsoft 5B: an AY-3-8910 at the CPU's clock

static struct { uint8_t regs[16], at; bool high[3]; uint32_t noise; int step; bool hold; int up; } ay;
static int16_t ay_loud[32];

static int ay_period(int n) { const int p = ay.regs[2 * n] | (ay.regs[2 * n + 1] & 15) << 8; return 16 * (p ? p : 1); }
static void ay_level(int n)
{
    const uint8_t mixer = ay.regs[7], v = ay.regs[8 + n];
    const bool on = (ay.high[n] || mixer >> n & 1) && (ay.noise & 1 || mixer >> (3 + n) & 1);
    C(n).level = !on ? 0 : ay_loud[v & 16 ? ay.step : (v & 15) ? (v & 15) * 2 + 1 : 0];
}
static void ay_step(int ch)
{
    const int n = ch - CH_EXTRA;
    if (n < 3) {
        ay.high[n] = !ay.high[n];
        C(n).next += ay_period(n);
        ay_level(n);
        return;
    }
    if (n == 3) {
        ay.noise = ay.noise >> 1 | ((ay.noise ^ ay.noise >> 3) & 1) << 16;
        C(3).next += 32 * ((ay.regs[6] & 31) ? ay.regs[6] & 31 : 1);
    } else {
        const int p = ay.regs[11] | ay.regs[12] << 8, shape = ay.regs[13];
        C(4).next += 16 * (p ? p : 1);
        if (!ay.hold) {
            ay.step += ay.up;
            if (ay.step < 0 || ay.step > 31) {
                if (!(shape & 8)) { ay.step = 0; ay.hold = true; }
                else if (shape & 1) { ay.hold = true; ay.step = ((shape & 4) != 0) != ((shape & 2) != 0) ? 31 : 0; }
                else if (shape & 2) { ay.up = -ay.up; ay.step += ay.up; }
                else ay.step &= 31;
            }
        }
    }
    for (int i = 0; i < 3; i++) ay_level(i);
}
void sound_5b(void)
{
    memset(&ay, 0, sizeof ay);
    ay.noise = 1;
    ay.regs[7] = 63;
    ay.up = 1;
    for (int i = 1; i < 32; i++) ay_loud[i] = (int16_t)lrint(5500 * pow(10, (i - 31) * 1.5 / 20));
    begin(5, ay_step);
}
void sound_5b_write(int reg, uint8_t v)
{
    if (!reg) { ay.at = v & 15; return; }
    apu_run(cpu.t);
    ay.regs[ay.at] = v;
    if (ay.at == 13) {
        ay.up = v & 4 ? 1 : -1;
        ay.step = v & 4 ? 0 : 31;
        ay.hold = false;
    }
    bool any = false, noise = false, envelope = false;
    for (int i = 0; i < 3; i++) {
        const bool on = ay.regs[8 + i] & 31;
        any |= on;
        noise |= on && !(ay.regs[7] >> (3 + i) & 1);
        envelope |= on && ay.regs[8 + i] & 16;
        // A tone nobody hears need not run
        if (on && !(ay.regs[7] >> i & 1)) later(i, ay_period(i));
        else C(i).next = CPU_NEVER;
        ay_level(i);
    }
    if (noise) later(3, 32); else C(3).next = CPU_NEVER;
    if (envelope) later(4, 16); else C(4).next = CPU_NEVER;
    (void)any;
}

// ---- Namco 163: up to 8 channels of waves from its memory, one after the other

uint8_t n163_ram[128];

static int n163_on(void) { return (n163_ram[0x7f] >> 4 & 7) + 1; }
static void n163_step(int ch)
{
    const int n = ch - CH_EXTRA;                // 0 is the one at 0x78
    uint8_t *p = &n163_ram[0x78 - 8 * n];
    const int length = 256 - (p[4] & 0xfc);
    uint32_t phase = p[1] | p[3] << 8 | p[5] << 16;
    phase = (phase + (p[0] | p[2] << 8 | (p[4] & 3) << 16)) % ((uint32_t)length << 16);
    p[1] = phase;
    p[3] = phase >> 8;
    p[5] = phase >> 16;
    const uint8_t at = (phase >> 16) + p[6];
    const int sample = n163_ram[at >> 1] >> (at & 1 ? 4 : 0) & 15;
    C(n).level = (sample - 8) * (p[7] & 15) * 24 / n163_on();
    C(n).next += 15 * n163_on();
}
void sound_n163_changed(void)
{
    for (int n = 0; n < 8; n++) {
        const uint8_t *p = &n163_ram[0x78 - 8 * n];
        if (n < n163_on() && p[7] & 15 && (p[0] | p[2] | (p[4] & 3))) later(n, 15 * (n + 1));
        else quiet(n);
    }
}
void sound_n163(void) { memset(n163_ram, 0, sizeof n163_ram); begin(8, n163_step); }

// ---- MMC5: two more pulses like the console's, and plain samples

static struct { uint8_t regs[8], step[2], length[2], on; int decay[2]; } m5;

static int m5_period(int n) { return 2 * ((m5.regs[4 * n + 2] | (m5.regs[4 * n + 3] & 7) << 8) + 1); }
static void m5_level(int n)
{
    static const uint8_t duties[4] = { 0x02, 0x06, 0x1e, 0xf9 };
    const uint8_t v = m5.regs[4 * n];
    C(n).level = duties[v >> 6] >> m5.step[n] & 1 ? (v & 16 ? v & 15 : m5.decay[n]) * 230 : 0;
}
static void m5_step(int ch)
{
    const int n = ch - CH_EXTRA;
    if (n < 2) {
        m5.step[n] = (m5.step[n] + 1) & 7;
        C(n).next += m5_period(n);
        m5_level(n);
        return;
    }
    if (n != 3) return;
    C(3).next += 7457;                          // the envelopes and lengths, 240 times a second
    static int tick;
    tick++;
    for (int i = 0; i < 2; i++) {
        const uint8_t v = m5.regs[4 * i];
        if (tick % ((v & 15) + 1) == 0) m5.decay[i] = m5.decay[i] ? m5.decay[i] - 1 : v & 32 ? 15 : 0;
        if (!(v & 32) && m5.length[i] && tick & 1 && !--m5.length[i]) quiet(i);
        if (m5.length[i]) m5_level(i);
    }
}
void sound_mmc5(void) { memset(&m5, 0, sizeof m5); begin(4, m5_step); C(3).next = cpu.t + 7457; }
void sound_mmc5_write(int reg, uint8_t v)
{
    static const uint8_t lengths[32] = { 10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
                                         12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30 };
    apu_run(cpu.t);
    if (reg < 8) {
        const int n = reg >> 2;
        m5.regs[reg] = v;
        if ((reg & 3) == 3) {
            m5.step[n] = 0;
            m5.decay[n] = 15;
            if (m5.on >> n & 1) m5.length[n] = lengths[v >> 3];
        }
    } else if (reg == 0x11) {
        if (v) C(2).level = v * 45;
    } else if (reg == 0x15) {
        m5.on = v;
        for (int n = 0; n < 2; n++) if (!(v >> n & 1)) m5.length[n] = 0;
    }
    for (int n = 0; n < 2; n++) {
        if (m5.length[n]) { later(n, m5_period(n)); m5_level(n); }
        else quiet(n);
    }
}
