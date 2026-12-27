// 6502 CPU as in the NES (2A03: no decimal mode), our own: all instructions, the undocumented ones too, with every bus
// cycle where the real one has it. State only: the code is in cpu6502_core.h.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define CPU_NEVER INT32_MAX

typedef struct {
    int32_t t;                      // cycles done. During a bus access: that cycle's number
    int32_t event_t;                // the machine has something to do from here on
    uint16_t pc;
    uint8_t a, x, y, s;
    uint8_t n, z;                   // N is bit 7 of n; Z is set if z is 0
    uint8_t c, v, d, i;             // 0 or 1
    // Interrupts are looked at in the last cycle but one of an instruction
    int32_t poll_t;                 // that cycle
    uint8_t poll_i;                 // and I as it was then
    uint8_t irq;                    // who pulls the IRQ line, a bit for each
    int32_t irq_t, nmi_t;           // the cycle in which the line went down; CPU_NEVER: no NMI
    bool jammed;
} cpu6502_t;

static inline uint8_t cpu_p(const cpu6502_t *c)     // without B
{
    return (c->n & 0x80) | c->v << 6 | 0x20 | c->d << 3 | c->i << 2 | (c->z ? 0 : 2) | c->c;
}

static inline void cpu_set_p(cpu6502_t *c, uint8_t p)
{
    c->n = p;
    c->z = !(p & 2);
    c->v = p >> 6 & 1;
    c->d = p >> 3 & 1;
    c->i = p >> 2 & 1;
    c->c = p & 1;
}

static inline void cpu_irq(cpu6502_t *c, uint8_t who, int32_t t)
{
    if (!c->irq) c->irq_t = t;
    c->irq |= who;
}
static inline void cpu_irq_off(cpu6502_t *c, uint8_t who) { c->irq &= ~who; }
