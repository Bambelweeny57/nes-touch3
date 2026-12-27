// 6502 CPU: the code. A template: the machine's .c file defines these and then includes this, so that its memory is
// compiled into the instructions.
//
//   CPU_READ(c, a)         a read cycle: the byte at a. c->t is that cycle's number
//   CPU_WRITE(c, a, v)     a write cycle
//   CPU_EVENT(c)           c->t has reached c->event_t: bring the rest up to c->t, and set the next event_t
//   CPU_FN                 optional: attributes for the functions (IRAM_ATTR)
//
// It gives the machine:
//   cpu_step(c)            one instruction, or taking an interrupt
//   cpu_run(c, until)      instructions until c->t >= until
//   cpu_reset(c)
#pragma once
#include "cpu6502.h"

#ifndef CPU_FN
#define CPU_FN
#endif

static inline uint8_t cpu_rd(cpu6502_t *c, uint16_t a) { c->t++; return CPU_READ(c, a); }
static inline void cpu_wr(cpu6502_t *c, uint16_t a, uint8_t v) { c->t++; CPU_WRITE(c, a, v); }
static inline uint8_t cpu_fetch(cpu6502_t *c) { return cpu_rd(c, c->pc++); }
static inline void cpu_push(cpu6502_t *c, uint8_t v) { cpu_wr(c, 0x100 | c->s--, v); }
static inline uint8_t cpu_pull(cpu6502_t *c) { return cpu_rd(c, 0x100 | ++c->s); }
static inline uint8_t cpu_nz(cpu6502_t *c, uint8_t v) { return c->n = c->z = v; }

// ---- Addresses

static inline uint16_t cpu_zpi(cpu6502_t *c, uint8_t by)
{
    const uint8_t a = cpu_fetch(c);
    cpu_rd(c, a);
    return (uint8_t)(a + by);
}

static inline uint16_t cpu_abs(cpu6502_t *c)
{
    const uint8_t lo = cpu_fetch(c);
    return lo | cpu_fetch(c) << 8;
}

// An index added to the low byte; the high one is put right a cycle later. Reads can do without if it was right
static inline uint16_t cpu_index(cpu6502_t *c, uint16_t base, uint8_t by, bool always)
{
    const uint16_t a = base + by;
    if (always || (a ^ base) & 0xff00) cpu_rd(c, (base & 0xff00) | (a & 0xff));
    return a;
}

static inline uint16_t cpu_izx(cpu6502_t *c)
{
    const uint8_t p = cpu_zpi(c, c->x), lo = cpu_rd(c, p);
    return lo | cpu_rd(c, (uint8_t)(p + 1)) << 8;
}

static inline uint16_t cpu_iz(cpu6502_t *c)
{
    const uint8_t p = cpu_fetch(c), lo = cpu_rd(c, p);
    return lo | cpu_rd(c, (uint8_t)(p + 1)) << 8;
}

// ---- Arithmetic

static inline void cpu_adc(cpu6502_t *c, uint8_t v)
{
    const int r = c->a + v + c->c;
    c->v = (~(c->a ^ v) & (c->a ^ r)) >> 7 & 1;
    c->c = r >> 8;
    c->a = cpu_nz(c, r);
}
static inline void cpu_sbc(cpu6502_t *c, uint8_t v) { cpu_adc(c, ~v); }

static inline void cpu_cmp(cpu6502_t *c, uint8_t r, uint8_t v)
{
    c->c = r >= v;
    cpu_nz(c, r - v);
}

static inline uint8_t cpu_asl(cpu6502_t *c, uint8_t v) { c->c = v >> 7; return cpu_nz(c, v << 1); }
static inline uint8_t cpu_lsr(cpu6502_t *c, uint8_t v) { c->c = v & 1; return cpu_nz(c, v >> 1); }
static inline uint8_t cpu_rol(cpu6502_t *c, uint8_t v) { const int in = c->c; c->c = v >> 7; return cpu_nz(c, v << 1 | in); }
static inline uint8_t cpu_ror(cpu6502_t *c, uint8_t v) { const int in = c->c; c->c = v & 1; return cpu_nz(c, v >> 1 | in << 7); }
static inline uint8_t cpu_inc(cpu6502_t *c, uint8_t v) { return cpu_nz(c, v + 1); }
static inline uint8_t cpu_dec(cpu6502_t *c, uint8_t v) { return cpu_nz(c, v - 1); }

static inline uint8_t cpu_slo(cpu6502_t *c, uint8_t v) { v = cpu_asl(c, v); c->a = cpu_nz(c, c->a | v); return v; }
static inline uint8_t cpu_rla(cpu6502_t *c, uint8_t v) { v = cpu_rol(c, v); c->a = cpu_nz(c, c->a & v); return v; }
static inline uint8_t cpu_sre(cpu6502_t *c, uint8_t v) { v = cpu_lsr(c, v); c->a = cpu_nz(c, c->a ^ v); return v; }
static inline uint8_t cpu_rra(cpu6502_t *c, uint8_t v) { v = cpu_ror(c, v); cpu_adc(c, v); return v; }
static inline uint8_t cpu_dcp(cpu6502_t *c, uint8_t v) { cpu_cmp(c, c->a, --v); return v; }
static inline uint8_t cpu_isc(cpu6502_t *c, uint8_t v) { cpu_sbc(c, ++v); return v; }

static inline void cpu_bit(cpu6502_t *c, uint8_t v)
{
    c->n = v;
    c->v = v >> 6 & 1;
    c->z = v & c->a;
}

static inline void cpu_branch(cpu6502_t *c, bool take)
{
    const int8_t by = cpu_fetch(c);
    if (!take) return;
    const uint16_t to = c->pc + by;
    cpu_rd(c, c->pc);
    if ((to ^ c->pc) & 0xff00) cpu_rd(c, (c->pc & 0xff00) | (to & 0xff));
    else c->poll_t = c->t - 2;              // this one does not look at the interrupts at its end
    c->pc = to;
}

// SHA, SHX, SHY, TAS: they store the register AND the address's high byte + 1, which also gets into the address
static inline void cpu_store_high(cpu6502_t *c, uint16_t base, uint8_t by, uint8_t v)
{
    uint16_t a = cpu_index(c, base, by, true);
    v &= (base >> 8) + 1;
    if ((a ^ base) & 0xff00) a = (a & 0xff) | v << 8;
    cpu_wr(c, a, v);
}

// BRK, IRQ and NMI from the third cycle on
static CPU_FN void cpu_interrupt(cpu6502_t *c, uint8_t b)
{
    cpu_push(c, c->pc >> 8);
    cpu_push(c, c->pc);
    // An NMI that comes until now takes this one's place
    const uint8_t p = cpu_p(c) | b;
    c->t++;
    if (c->t >= c->event_t) CPU_EVENT(c);
    c->t--;
    cpu_push(c, p);
    uint16_t vector = 0xfffe;
    if (c->nmi_t < c->t) {
        c->nmi_t = CPU_NEVER;
        vector = 0xfffa;
    }
    c->i = 1;
    const uint8_t lo = cpu_rd(c, vector);
    c->pc = lo | cpu_rd(c, vector + 1) << 8;
    c->poll_t = INT32_MIN;                  // the first instruction of the handler always runs
}

// ---- One opcode

#define R(a)        cpu_rd(c, a)
#define W(a, v)     cpu_wr(c, a, v)
#define IMP         R(c->pc)
#define ZP          cpu_fetch(c)
#define ZPX         cpu_zpi(c, c->x)
#define ZPY         cpu_zpi(c, c->y)
#define ABS         cpu_abs(c)
#define ABX(always) cpu_index(c, cpu_abs(c), c->x, always)
#define ABY(always) cpu_index(c, cpu_abs(c), c->y, always)
#define IZX         cpu_izx(c)
#define IZY(always) cpu_index(c, cpu_iz(c), c->y, always)
#define MODIFY(address, op) { const uint16_t a = address; const uint8_t v = R(a); W(a, v); W(a, op(c, v)); } break
// The eight ways to address of the usual accumulator instructions; base is the opcode with (zp,X)
#define EIGHT(base, DO) \
    case base:        DO(R(IZX)); break; \
    case base + 0x04: DO(R(ZP)); break; \
    case base + 0x08: DO(cpu_fetch(c)); break; \
    case base + 0x0c: DO(R(ABS)); break; \
    case base + 0x10: DO(R(IZY(false))); break; \
    case base + 0x14: DO(R(ZPX)); break; \
    case base + 0x18: DO(R(ABY(false))); break; \
    case base + 0x1c: DO(R(ABX(false))); break;
#define SHIFT(base, op) \
    case base:        MODIFY(ZP, op); \
    case base + 0x04: IMP; c->a = op(c, c->a); break; \
    case base + 0x08: MODIFY(ABS, op); \
    case base + 0x10: MODIFY(ZPX, op); \
    case base + 0x18: MODIFY(ABX(true), op);
#define BOTH(base, op)      /* undocumented: a shift or count, and arithmetic with the result */ \
    case base:        MODIFY(IZX, op); \
    case base + 0x04: MODIFY(ZP, op); \
    case base + 0x0c: MODIFY(ABS, op); \
    case base + 0x10: MODIFY(IZY(true), op); \
    case base + 0x14: MODIFY(ZPX, op); \
    case base + 0x18: MODIFY(ABY(true), op); \
    case base + 0x1c: MODIFY(ABX(true), op);
#define DO_ORA(v) c->a = cpu_nz(c, c->a | (v))
#define DO_AND(v) c->a = cpu_nz(c, c->a & (v))
#define DO_EOR(v) c->a = cpu_nz(c, c->a ^ (v))
#define DO_ADC(v) cpu_adc(c, v)
#define DO_SBC(v) cpu_sbc(c, v)
#define DO_CMP(v) cpu_cmp(c, c->a, v)
#define DO_LDA(v) c->a = cpu_nz(c, v)
#define DO_LAX(v) c->a = c->x = cpu_nz(c, v)

static CPU_FN void cpu_op(cpu6502_t *c)
{
    const uint8_t op = cpu_fetch(c);
    switch (op) {
    EIGHT(0x01, DO_ORA) EIGHT(0x21, DO_AND) EIGHT(0x41, DO_EOR) EIGHT(0x61, DO_ADC)
    EIGHT(0xa1, DO_LDA) EIGHT(0xc1, DO_CMP) EIGHT(0xe1, DO_SBC)
    SHIFT(0x06, cpu_asl) SHIFT(0x26, cpu_rol) SHIFT(0x46, cpu_lsr) SHIFT(0x66, cpu_ror)
    BOTH(0x03, cpu_slo) BOTH(0x23, cpu_rla) BOTH(0x43, cpu_sre) BOTH(0x63, cpu_rra) BOTH(0xc3, cpu_dcp) BOTH(0xe3, cpu_isc)

    case 0xc6: MODIFY(ZP, cpu_dec);
    case 0xce: MODIFY(ABS, cpu_dec);
    case 0xd6: MODIFY(ZPX, cpu_dec);
    case 0xde: MODIFY(ABX(true), cpu_dec);
    case 0xe6: MODIFY(ZP, cpu_inc);
    case 0xee: MODIFY(ABS, cpu_inc);
    case 0xf6: MODIFY(ZPX, cpu_inc);
    case 0xfe: MODIFY(ABX(true), cpu_inc);

    case 0x81: W(IZX, c->a); break;
    case 0x85: W(ZP, c->a); break;
    case 0x8d: W(ABS, c->a); break;
    case 0x91: W(IZY(true), c->a); break;
    case 0x95: W(ZPX, c->a); break;
    case 0x99: W(ABY(true), c->a); break;
    case 0x9d: W(ABX(true), c->a); break;
    case 0x86: W(ZP, c->x); break;
    case 0x8e: W(ABS, c->x); break;
    case 0x96: W(ZPY, c->x); break;
    case 0x84: W(ZP, c->y); break;
    case 0x8c: W(ABS, c->y); break;
    case 0x94: W(ZPX, c->y); break;
    case 0x83: W(IZX, c->a & c->x); break;                              // SAX
    case 0x87: W(ZP, c->a & c->x); break;
    case 0x8f: W(ABS, c->a & c->x); break;
    case 0x97: W(ZPY, c->a & c->x); break;

    case 0xa2: c->x = cpu_nz(c, cpu_fetch(c)); break;
    case 0xa6: c->x = cpu_nz(c, R(ZP)); break;
    case 0xae: c->x = cpu_nz(c, R(ABS)); break;
    case 0xb6: c->x = cpu_nz(c, R(ZPY)); break;
    case 0xbe: c->x = cpu_nz(c, R(ABY(false))); break;
    case 0xa0: c->y = cpu_nz(c, cpu_fetch(c)); break;
    case 0xa4: c->y = cpu_nz(c, R(ZP)); break;
    case 0xac: c->y = cpu_nz(c, R(ABS)); break;
    case 0xb4: c->y = cpu_nz(c, R(ZPX)); break;
    case 0xbc: c->y = cpu_nz(c, R(ABX(false))); break;
    case 0xa3: DO_LAX(R(IZX)); break;
    case 0xa7: DO_LAX(R(ZP)); break;
    case 0xaf: DO_LAX(R(ABS)); break;
    case 0xb3: DO_LAX(R(IZY(false))); break;
    case 0xb7: DO_LAX(R(ZPY)); break;
    case 0xbf: DO_LAX(R(ABY(false))); break;

    case 0xe0: cpu_cmp(c, c->x, cpu_fetch(c)); break;
    case 0xe4: cpu_cmp(c, c->x, R(ZP)); break;
    case 0xec: cpu_cmp(c, c->x, R(ABS)); break;
    case 0xc0: cpu_cmp(c, c->y, cpu_fetch(c)); break;
    case 0xc4: cpu_cmp(c, c->y, R(ZP)); break;
    case 0xcc: cpu_cmp(c, c->y, R(ABS)); break;
    case 0x24: cpu_bit(c, R(ZP)); break;
    case 0x2c: cpu_bit(c, R(ABS)); break;

    case 0xaa: IMP; c->x = cpu_nz(c, c->a); break;
    case 0xa8: IMP; c->y = cpu_nz(c, c->a); break;
    case 0x8a: IMP; c->a = cpu_nz(c, c->x); break;
    case 0x98: IMP; c->a = cpu_nz(c, c->y); break;
    case 0xba: IMP; c->x = cpu_nz(c, c->s); break;
    case 0x9a: IMP; c->s = c->x; break;
    case 0xe8: IMP; c->x = cpu_nz(c, c->x + 1); break;
    case 0xca: IMP; c->x = cpu_nz(c, c->x - 1); break;
    case 0xc8: IMP; c->y = cpu_nz(c, c->y + 1); break;
    case 0x88: IMP; c->y = cpu_nz(c, c->y - 1); break;
    case 0x18: IMP; c->c = 0; break;
    case 0x38: IMP; c->c = 1; break;
    case 0xb8: IMP; c->v = 0; break;
    case 0xd8: IMP; c->d = 0; break;
    case 0xf8: IMP; c->d = 1; break;
    case 0x58: IMP; c->poll_i = c->i; c->i = 0; return;                 // these count one instruction later
    case 0x78: IMP; c->poll_i = c->i; c->i = 1; return;

    case 0x10: cpu_branch(c, !(c->n & 0x80)); break;
    case 0x30: cpu_branch(c, c->n & 0x80); break;
    case 0x50: cpu_branch(c, !c->v); break;
    case 0x70: cpu_branch(c, c->v); break;
    case 0x90: cpu_branch(c, !c->c); break;
    case 0xb0: cpu_branch(c, c->c); break;
    case 0xd0: cpu_branch(c, c->z); break;
    case 0xf0: cpu_branch(c, !c->z); break;

    case 0x4c: c->pc = ABS; break;
    case 0x6c: {
        const uint16_t p = ABS;
        const uint8_t lo = R(p);
        c->pc = lo | R((p & 0xff00) | (uint8_t)(p + 1)) << 8;
        break;
    }
    case 0x20: {
        const uint8_t lo = cpu_fetch(c);
        R(0x100 | c->s);
        cpu_push(c, c->pc >> 8);
        cpu_push(c, c->pc);
        c->pc = lo | R(c->pc) << 8;
        break;
    }
    case 0x60: {
        IMP;
        R(0x100 | c->s);
        const uint8_t lo = cpu_pull(c);
        c->pc = lo | cpu_pull(c) << 8;
        R(c->pc++);
        break;
    }
    case 0x40: {
        IMP;
        R(0x100 | c->s);
        cpu_set_p(c, cpu_pull(c));
        const uint8_t lo = cpu_pull(c);
        c->pc = lo | cpu_pull(c) << 8;
        break;
    }
    case 0x00: cpu_fetch(c); cpu_interrupt(c, 0x10); break;
    case 0x48: IMP; cpu_push(c, c->a); break;
    case 0x08: IMP; cpu_push(c, cpu_p(c) | 0x10); break;
    case 0x68: IMP; R(0x100 | c->s); c->a = cpu_nz(c, cpu_pull(c)); break;
    case 0x28: IMP; R(0x100 | c->s); c->poll_i = c->i; cpu_set_p(c, cpu_pull(c)); return;

    // ---- The rest of the undocumented ones
    case 0x0b: case 0x2b: DO_AND(cpu_fetch(c)); c->c = c->a >> 7; break;                    // ANC
    case 0x4b: c->a = cpu_lsr(c, c->a & cpu_fetch(c)); break;                               // ALR
    case 0x6b:                                                                              // ARR
        c->a = cpu_nz(c, (c->a & cpu_fetch(c)) >> 1 | c->c << 7);
        c->c = c->a >> 6 & 1;
        c->v = (c->a >> 6 ^ c->a >> 5) & 1;
        break;
    case 0x8b: c->a = cpu_nz(c, (c->a | 0xee) & c->x & cpu_fetch(c)); break;                // XAA: varies from chip to chip
    case 0xab: c->a = c->x = cpu_nz(c, (c->a | 0xee) & cpu_fetch(c)); break;                // LXA
    case 0xcb: {                                                                            // AXS
        const uint8_t v = cpu_fetch(c), r = c->a & c->x;
        cpu_cmp(c, r, v);
        c->x = r - v;
        break;
    }
    case 0xeb: cpu_sbc(c, cpu_fetch(c)); break;
    case 0xbb: c->a = c->x = c->s = cpu_nz(c, c->s & R(ABY(false))); break;                 // LAS
    case 0x93: cpu_store_high(c, cpu_iz(c), c->y, c->a & c->x); break;
    case 0x9f: cpu_store_high(c, ABS, c->y, c->a & c->x); break;
    case 0x9e: cpu_store_high(c, ABS, c->y, c->x); break;
    case 0x9c: cpu_store_high(c, ABS, c->x, c->y); break;
    case 0x9b: c->s = c->a & c->x; cpu_store_high(c, ABS, c->y, c->s); break;

    case 0x1a: case 0x3a: case 0x5a: case 0x7a: case 0xda: case 0xea: case 0xfa: IMP; break;
    case 0x80: case 0x82: case 0x89: case 0xc2: case 0xe2: cpu_fetch(c); break;
    case 0x04: case 0x44: case 0x64: R(ZP); break;
    case 0x0c: R(ABS); break;
    case 0x14: case 0x34: case 0x54: case 0x74: case 0xd4: case 0xf4: R(ZPX); break;
    case 0x1c: case 0x3c: case 0x5c: case 0x7c: case 0xdc: case 0xfc: R(ABX(false)); break;
    default: IMP; c->pc--; c->jammed = true; break;                     // it hangs until a reset
    }
    c->poll_i = c->i;
}

static inline void cpu_step(cpu6502_t *c)
{
    if (c->nmi_t <= c->poll_t || (c->irq && !c->poll_i && c->irq_t <= c->poll_t)) {
        R(c->pc);
        R(c->pc);
        if (c->nmi_t <= c->poll_t) {        // for certain this one, not only if it is quick enough
            cpu_push(c, c->pc >> 8);
            cpu_push(c, c->pc);
            cpu_push(c, cpu_p(c));
            c->nmi_t = CPU_NEVER;
            c->i = 1;
            const uint8_t lo = R(0xfffa);
            c->pc = lo | R(0xfffb) << 8;
            c->poll_t = INT32_MIN;
        } else {
            cpu_interrupt(c, 0);
        }
        c->poll_i = 1;
        return;
    }
    c->poll_t = INT32_MAX;
    cpu_op(c);
    if (c->poll_t == INT32_MAX) c->poll_t = c->t - 1;
}

static CPU_FN void cpu_run(cpu6502_t *c, int32_t until)
{
    while (c->t < until) {
        if (c->t >= c->event_t) CPU_EVENT(c);
        cpu_step(c);
    }
}

static void cpu_reset(cpu6502_t *c)         // seven cycles, like an interrupt that cannot write
{
    c->s -= 3;
    c->i = c->poll_i = 1;
    c->irq = 0;
    c->nmi_t = CPU_NEVER;
    c->poll_t = INT32_MIN;
    c->jammed = false;
    c->t += 5;
    const uint8_t lo = R(0xfffc);
    c->pc = lo | R(0xfffd) << 8;
}

#undef R
#undef W
#undef IMP
#undef ZP
#undef ZPX
#undef ZPY
#undef ABS
#undef ABX
#undef ABY
#undef IZX
#undef IZY
#undef MODIFY
#undef EIGHT
#undef SHIFT
#undef BOTH
