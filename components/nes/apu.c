// The sound: two pulses, triangle, noise and samples (DMC), and the frame counter. Each channel only does something when
// its output changes. That change is added to the samples as a step without the frequencies above half the sample rate
#include "chips.h"
#include <math.h>

channel_t channels[CHANNELS];
int channels_n = CH_EXTRA;
void (*extra_step)(int ch);
int apu_steal;

typedef struct {
    bool on;                            // 0x4015
    uint8_t duty, step;
    uint16_t period;
    uint8_t length, was;                // was: before it was last counted
    bool hold;                          // length does not count; the envelope loops
    bool constant, start;
    uint8_t volume, divider, decay;
    bool sweep_on, sweep_down, sweep_reload;
    uint8_t sweep_period, sweep_shift, sweep_divider;
} voice_t;
static voice_t pulse[2], noise;
static struct {
    bool on, hold, reload;
    uint8_t length, was, linear, linear_from, step;
    uint16_t period;
} tri;
static uint16_t shift;                  // of the noise
static bool noise_short;
static struct {
    bool irq_on, loop, silent, full;
    uint8_t level, buffer, bits, left;  // left: bits until the next byte
    uint16_t period, address, start, remaining, length;
} dmc;
static struct { bool five, irq_off, irq; int32_t from, irq_t, half_t; int at; } seq;       // the frame counter
static int32_t done;                    // everything has run up to there
static bool pal;

static const uint8_t lengths[32] = { 10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
                                     12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30 };
static const uint16_t noise_periods[2][16] = {
    { 4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068 },
    { 4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708, 944, 1890, 3778 } };
static const uint16_t dmc_periods[2][16] = {
    { 428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54 },
    { 398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118, 98, 78, 66, 50 } };

// ---- Samples

enum { TAPS = 16, PHASES = 64, UNITY = 1 << 14 };
static int16_t kernel[PHASES][TAPS];
static int32_t steps[NES_SOUND_MAX + TAPS + 4];
static int16_t samples[NES_SOUND_MAX];
static uint32_t per_cycle;              // samples a cycle, in 1 / 2^26
static uint32_t offset;                 // of cycle 0, the same
static int32_t start_t;                 // which cycle that is
static int32_t sum, slow;               // where the samples are, and their mean
static int16_t mix_pulse[31], mix_rest[203];
static int mixed;

static void make_tables(void)
{
    for (int p = 0; p < PHASES; p++) {
        double k[TAPS], all = 0;
        for (int i = 0; i < TAPS; i++) {
            const double x = i - (TAPS / 2 - 1) - (double)p / PHASES, w = (x + TAPS / 2.0) / TAPS;
            const double s = fabs(x) < 1e-9 ? 1 : sin(M_PI * 0.9 * x) / (M_PI * 0.9 * x);
            all += k[i] = s * (0.42 - 0.5 * cos(2 * M_PI * w) + 0.08 * cos(4 * M_PI * w));
        }
        int left = UNITY;
        for (int i = 0; i < TAPS; i++) left -= kernel[p][i] = (int16_t)lrint(k[i] / all * UNITY);
        kernel[p][TAPS / 2 - 1] += left;                    // exact, or the level would drift
    }
    for (int n = 1; n < 31; n++) mix_pulse[n] = lrint(24000 * 95.52 / (8128.0 / n + 100));
    for (int n = 1; n < 203; n++) mix_rest[n] = lrint(24000 * 163.67 / (24329.0 / n + 100));
}

static FAST void mix(int32_t t)
{
    int v = mix_pulse[channels[CH_PULSE1].level + channels[CH_PULSE2].level]
            + mix_rest[3 * channels[CH_TRIANGLE].level + 2 * channels[CH_NOISE].level + channels[CH_DMC].level];
    for (int i = CH_EXTRA; i < channels_n; i++) v += channels[i].level;
    const int d = v - mixed;
    if (!d) return;
    mixed = v;
    const uint64_t at = (uint64_t)(uint32_t)(t - start_t) * per_cycle + offset;
    const int16_t *k = kernel[at >> 20 & (PHASES - 1)];
    const uint32_t s = at >> 26;
    if (s >= NES_SOUND_MAX) return;
    for (int i = 0; i < TAPS; i++) steps[s + i] += d * k[i];
}

void apu_end_frame(int32_t t0)
{
    apu_run(t0);
    const uint64_t at = (uint64_t)(uint32_t)(t0 - start_t) * per_cycle + offset;
    int n = at >> 26;
    if (n > NES_SOUND_MAX) n = NES_SOUND_MAX;
    offset = at & ((1 << 26) - 1);
    start_t = 0;
    for (int i = 0; i < n; i++) {
        sum += steps[i];
        const int v = sum >> 14;
        slow += (v * 4096 - slow) >> 8;                    // the mean goes: a high pass at 30 Hz
        const int out = v - (slow >> 12);
        samples[i] = out > 32767 ? 32767 : out < -32768 ? -32768 : out;
    }
    memmove(steps, steps + n, (TAPS + 4) * sizeof *steps);
    memset(steps + TAPS + 4, 0, NES_SOUND_MAX * sizeof *steps);
    nes.sound = samples;
    nes.sound_n = n;
    done -= t0;
    seq.from -= t0;
    seq.half_t -= t0;
    if (seq.irq_t != CPU_NEVER) seq.irq_t -= t0;
    for (int i = 0; i < CHANNELS; i++)
        if (channels[i].next != CPU_NEVER) channels[i].next -= t0;
}

void apu_rate(double cpu_hz, int hz) { per_cycle = (uint32_t)(hz / cpu_hz * (1 << 26) + 0.5); }

// ---- Channels

static int volume(const voice_t *v) { return !v->length ? 0 : v->constant ? v->volume : v->decay; }

static int sweep_target(int n)
{
    const voice_t *v = &pulse[n];
    const int by = v->period >> v->sweep_shift;
    return v->sweep_down ? v->period - by - (n == 0) : v->period + by;
}

static bool on_duty(const voice_t *v) { static const uint8_t duties[4] = { 0x02, 0x06, 0x1e, 0xf9 }; return duties[v->duty] >> v->step & 1; }

static void set_pulse(int n, int32_t t)         // something about it has changed
{
    const voice_t *v = &pulse[n];
    channel_t *ch = &channels[n];
    const int loud = v->period < 8 || (!v->sweep_down && sweep_target(n) > 0x7ff) ? 0 : volume(v);
    ch->level = on_duty(v) ? loud : 0;
    if (!loud) ch->next = CPU_NEVER;
    else if (ch->next == CPU_NEVER) ch->next = t + 2 * (v->period + 1);
}

static void set_noise(int32_t t)
{
    channel_t *ch = &channels[CH_NOISE];
    const int loud = volume(&noise);
    ch->level = shift & 1 ? 0 : loud;
    if (!loud) ch->next = CPU_NEVER;
    else if (ch->next == CPU_NEVER) ch->next = t + noise.period;
}

static void set_triangle(int32_t t)
{
    channel_t *ch = &channels[CH_TRIANGLE];
    const bool runs = tri.length && tri.linear && tri.period >= 2;      // quicker: nobody hears it
    if (!runs) ch->next = CPU_NEVER;                                    // it stays where it is
    else if (ch->next == CPU_NEVER) ch->next = t + tri.period + 1;
}

static void dmc_fill(int32_t t)
{
    if (dmc.full || !dmc.remaining) return;
    dmc.buffer = nes_peek(dmc.address);
    dmc.full = true;
    apu_steal += 4;
    dmc.address = dmc.address == 0xffff ? 0x8000 : dmc.address + 1;
    if (--dmc.remaining) return;
    if (dmc.loop) {
        dmc.address = dmc.start;
        dmc.remaining = dmc.length;
    } else if (dmc.irq_on) {
        cpu_irq(&cpu, IRQ_DMC, t);
    }
}

static void dmc_step(int32_t t)
{
    channel_t *ch = &channels[CH_DMC];
    if (!dmc.silent) {
        if (dmc.bits & 1) { if (dmc.level <= 125) dmc.level += 2; }
        else if (dmc.level >= 2) dmc.level -= 2;
        ch->level = dmc.level;
    }
    dmc.bits >>= 1;
    if (!--dmc.left) {
        dmc.left = 8;
        dmc.silent = !dmc.full;
        if (dmc.full) {
            dmc.bits = dmc.buffer;
            dmc.full = false;
            dmc_fill(t);
        }
    }
    ch->next += dmc.period;
}

static FAST void step(int i)
{
    channel_t *ch = &channels[i];
    switch (i) {
    case CH_PULSE1: case CH_PULSE2: {
        voice_t *v = &pulse[i];
        v->step = (v->step + 1) & 7;
        ch->level = on_duty(v) ? volume(v) : 0;
        ch->next += 2 * (v->period + 1);
        break;
    }
    case CH_TRIANGLE:
        tri.step = (tri.step + 1) & 31;
        ch->level = tri.step < 16 ? 15 - tri.step : tri.step - 16;
        ch->next += tri.period + 1;
        break;
    case CH_NOISE: {
        const int bit = (shift ^ shift >> (noise_short ? 6 : 1)) & 1;
        shift = shift >> 1 | bit << 14;
        ch->level = shift & 1 ? 0 : volume(&noise);
        ch->next += noise.period;
        break;
    }
    case CH_DMC: dmc_step(ch->next); break;
    default: extra_step(i);
    }
}

// ---- The frame counter

static void envelope(voice_t *v)
{
    if (v->start) {
        v->start = false;
        v->decay = 15;
        v->divider = v->volume;
    } else if (v->divider) {
        v->divider--;
    } else {
        v->divider = v->volume;
        if (v->decay) v->decay--;
        else if (v->hold) v->decay = 15;
    }
}

static void clock_frame(int32_t t, bool half)
{
    envelope(&pulse[0]);
    envelope(&pulse[1]);
    envelope(&noise);
    if (tri.reload) tri.linear = tri.linear_from;
    else if (tri.linear) tri.linear--;
    if (!tri.hold) tri.reload = false;
    if (half) {
        seq.half_t = t;
        noise.was = noise.length;
        tri.was = tri.length;
        for (int n = 0; n < 2; n++) {
            voice_t *v = &pulse[n];
            v->was = v->length;
            if (v->length && !v->hold) v->length--;
            if (!v->sweep_divider && v->sweep_on && v->sweep_shift && v->period >= 8) {
                const int to = sweep_target(n);
                if (to >= 0 && to <= 0x7ff) v->period = to;
            }
            if (!v->sweep_divider || v->sweep_reload) {
                v->sweep_divider = v->sweep_period;
                v->sweep_reload = false;
            } else {
                v->sweep_divider--;
            }
        }
        if (noise.length && !noise.hold) noise.length--;
        if (tri.length && !tri.hold) tri.length--;
    }
    set_pulse(0, t);
    set_pulse(1, t);
    set_triangle(t);
    set_noise(t);
    mix(t);
}

static const uint16_t *seq_times(void)
{
    static const uint16_t times[2][5] = { { 7457, 14913, 22371, 29829, 37281 }, { 8313, 16627, 24939, 33253, 41565 } };
    return times[pal];
}
static int32_t seq_next(void) { return seq.from + seq_times()[seq.at < 3 ? seq.at : 3 + seq.five]; }

static void seq_step(void)
{
    const int32_t t = seq_next();
    if (seq.at < 3) {
        clock_frame(t, seq.at == 1);
        seq.at++;
        return;
    }
    clock_frame(t, true);
    if (!seq.five && !seq.irq_off) {
        seq.irq = true;
        seq.irq_t = t - 1;
        cpu_irq(&cpu, IRQ_FRAME, t - 1);
    }
    seq.from = t + 1;
    seq.at = 0;
}

FAST void apu_run(int32_t t)
{
    while (done < t) {
        const int32_t frame = seq_next(), end = frame < t ? frame : t;
        for (;;) {
            int first = 0;
            for (int i = 1; i < channels_n; i++) if (channels[i].next < channels[first].next) first = i;
            const int32_t now = channels[first].next;
            if (now > end) break;
            for (int i = first; i < channels_n; i++) if (channels[i].next == now) step(i);
            mix(now);
        }
        done = end;
        if (end == frame) seq_step();
    }
}

int32_t apu_next_event(void)
{
    int32_t next = CPU_NEVER;
    if (!seq.five && !seq.irq_off) next = seq_next() - (seq.at < 3 ? 0 : 1);
    if (dmc.remaining) {                // it needs the bus then
        const int32_t t = channels[CH_DMC].next + (dmc.left - 1) * dmc.period;
        if (t < next) next = t;
    }
    return next;
}

// ---- The CPU's side

uint8_t apu_read_status(void)
{
    apu_run(cpu.t);
    // The flag comes a cycle before the counter's last step
    if (!seq.irq && !seq.five && !seq.irq_off && seq.at == 3 && cpu.t >= seq_next() - 1) {
        seq.irq = true;
        seq.irq_t = seq_next() - 1;
    }
    const uint8_t v = (pulse[0].length > 0) | (pulse[1].length > 0) << 1 | (tri.length > 0) << 2 | (noise.length > 0) << 3
                      | (dmc.remaining > 0) << 4 | seq.irq << 6 | (cpu.irq & IRQ_DMC ? 0x80 : 0);
    if (cpu.t >= seq.irq_t && cpu.t < seq.irq_t + 2) return v;      // it is set three times in a row
    seq.irq = false;
    cpu_irq_off(&cpu, IRQ_FRAME);
    return v;
}

static void write_voice(voice_t *v, int reg, uint8_t x)
{
    if (reg == 0) {
        v->duty = x >> 6;
        v->hold = x & 0x20;
        v->constant = x & 0x10;
        v->volume = x & 15;
    } else if (reg == 3) {
        if (v->on && !(v->was && seq.half_t > cpu.t)) v->length = lengths[x >> 3];
        v->start = true;
    }
}

void apu_write(uint16_t a, uint8_t v)
{
    const int32_t t = cpu.t;
    const int reg = a & 3;
    // What has to do with the lengths comes a cycle late: after they are counted, if that is in the next one
    apu_run(a < 0x4010 && (reg == 0 || reg == 3) ? t + 1 : t);
    switch (a) {
    case 0x4000: case 0x4001: case 0x4002: case 0x4003: case 0x4004: case 0x4005: case 0x4006: case 0x4007: {
        const int n = a >> 2 & 1;
        voice_t *p = &pulse[n];
        write_voice(p, reg, v);
        if (reg == 1) {
            p->sweep_on = v & 0x80;
            p->sweep_period = v >> 4 & 7;
            p->sweep_down = v & 8;
            p->sweep_shift = v & 7;
            p->sweep_reload = true;
        } else if (reg == 2) {
            p->period = (p->period & 0x700) | v;
        } else if (reg == 3) {
            p->period = (p->period & 0xff) | (v & 7) << 8;
            p->step = 0;
        }
        set_pulse(n, t);
        break;
    }
    case 0x4008:
        tri.hold = v & 0x80;
        tri.linear_from = v & 0x7f;
        break;
    case 0x400a: tri.period = (tri.period & 0x700) | v; set_triangle(t); break;
    case 0x400b:
        tri.period = (tri.period & 0xff) | (v & 7) << 8;
        if (tri.on && !(tri.was && seq.half_t > t)) tri.length = lengths[v >> 3];
        tri.reload = true;
        set_triangle(t);
        break;
    case 0x400c: case 0x400f: write_voice(&noise, reg, v); set_noise(t); break;
    case 0x400e:
        noise.period = noise_periods[pal][v & 15];
        noise_short = v & 0x80;
        break;
    case 0x4010:
        dmc.irq_on = v & 0x80;
        dmc.loop = v & 0x40;
        dmc.period = dmc_periods[pal][v & 15];
        if (!dmc.irq_on) cpu_irq_off(&cpu, IRQ_DMC);
        break;
    case 0x4011: channels[CH_DMC].level = dmc.level = v & 0x7f; break;
    case 0x4012: dmc.start = 0xc000 | v << 6; break;
    case 0x4013: dmc.length = v << 4 | 1; break;
    case 0x4015:
        cpu_irq_off(&cpu, IRQ_DMC);
        for (int n = 0; n < 2; n++) if (!(pulse[n].on = v >> n & 1)) pulse[n].length = 0;
        if (!(tri.on = v >> 2 & 1)) tri.length = 0;
        if (!(noise.on = v >> 3 & 1)) noise.length = 0;
        if (!(v & 16)) {
            dmc.remaining = 0;
        } else if (!dmc.remaining) {
            dmc.address = dmc.start;
            dmc.remaining = dmc.length;
            dmc_fill(t);
        }
        set_pulse(0, t);
        set_pulse(1, t);
        set_triangle(t);
        set_noise(t);
        break;
    case 0x4017:
        seq.five = v & 0x80;
        seq.irq_off = v & 0x40;
        if (seq.irq_off) {
            seq.irq = false;
            cpu_irq_off(&cpu, IRQ_FRAME);
        }
        seq.from = t + (t & 1 ? 3 : 4);
        seq.irq_t = CPU_NEVER;
        seq.at = 0;
        if (seq.five) clock_frame(t, true);
        break;
    }
    mix(t);
    nes_schedule();
}

void apu_init(void) { make_tables(); }

void apu_reset(bool is_pal, bool power)
{
    pal = is_pal;
    memset(pulse, 0, sizeof pulse);
    memset(&noise, 0, sizeof noise);
    memset(&dmc, 0, sizeof dmc);
    const uint8_t step_was = tri.step;
    const bool hold_was = tri.hold;             // the triangle knows nothing of the reset button
    memset(&tri, 0, sizeof tri);
    if (!power) { tri.step = step_was; tri.hold = hold_was; }
    const bool five = seq.five && !power, irq_off = seq.irq_off && !power;
    memset(&seq, 0, sizeof seq);
    seq.five = five;
    seq.irq_off = irq_off;
    seq.irq_t = CPU_NEVER;
    seq.half_t = 0;
    shift = 1;
    noise.period = noise_periods[pal][0];
    dmc.period = dmc_periods[pal][0];
    dmc.left = 8;
    dmc.silent = true;
    dmc.start = 0xc000;
    dmc.length = 1;
    for (int i = 0; i < CHANNELS; i++) channels[i] = (channel_t){ CPU_NEVER, 0 };
    channels[CH_TRIANGLE].level = tri.step < 16 ? 15 - tri.step : tri.step - 16;
    channels[CH_DMC].next = dmc.period;
    done = start_t = 0;
    seq.from = 0;
    apu_steal = 0;
    memset(steps, 0, sizeof steps);
    offset = 0;
    mix(0);
    sum = (steps[0] = 0, 0);
    memset(steps, 0, sizeof steps);         // the level at the start is silence, not a click
    slow = 0;
}
