// Runs our 6502 against SingleStepTests' files (nes6502/v1/*.json): registers, memory, and every bus cycle. The B flag is not
// compared (it is only in what is pushed), nor what the opcodes that hang the CPU do after
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int a, v, w; } cycle_t;
static unsigned char mem[65536];
static cycle_t did[32];
static int n_did;
static unsigned char bus_read(int a) { did[n_did++ & 31] = (cycle_t){ a, mem[a], 0 }; return mem[a]; }
static void bus_write(int a, int v) { did[n_did++ & 31] = (cycle_t){ a, v, 1 }; mem[a] = v; }
#define CPU_READ(c, a) bus_read(a)
#define CPU_WRITE(c, a, v) bus_write(a, v)
#define CPU_EVENT(c) ((void)0)
#include "cpu6502_core.h"

static const char *p;
static int number(void)         // the next one, whatever is before it
{
    while (*p < '0' || *p > '9') p++;
    int v = 0;
    while (*p >= '0' && *p <= '9') v = v * 10 + *p++ - '0';
    return v;
}
static void to(const char *key) { p = strstr(p, key) + strlen(key); }
static bool more(void)          // another [ ... ] in this list?
{
    while (*p != '[' && *p != ']') p++;
    return *p == '[';
}

int main(int argc, char **argv)
{
    int bad = 0;
    for (int f = 1; f < argc; f++) {
        FILE *file = fopen(argv[f], "rb");
        if (!file) return 2;
        fseek(file, 0, SEEK_END);
        const long size = ftell(file);
        rewind(file);
        char *text = malloc(size + 1);
        if (fread(text, 1, size, file) != (size_t)size) return 2;
        text[size] = 0;
        fclose(file);
        p = text;
        int count = 0, fails = 0;
        while ((p = strstr(p, "\"name\""))) {
            to("\"name\"");
            const char *name = p;
            cpu6502_t c = { .event_t = CPU_NEVER, .nmi_t = CPU_NEVER, .poll_i = 1 };
            int r[2][6];                                        // pc s a x y p
            static int ram[64][2];
            int n = 0;
            for (int k = 0; k < 2; k++) {
                to(k ? "\"final\"" : "\"initial\"");
                for (int i = 0; i < 6; i++) r[k][i] = number();
                to("\"ram\"");
                while (*p != '[') p++;
                p++;
                for (n = 0; more(); n++) {
                    ram[n][0] = number();
                    ram[n][1] = number();
                    if (!k) mem[ram[n][0]] = ram[n][1];
                    while (*p != ']') p++;
                    p++;
                }
                if (k) break;
                c.pc = r[0][0], c.s = r[0][1], c.a = r[0][2], c.x = r[0][3], c.y = r[0][4];
                cpu_set_p(&c, r[0][5]);
            }
            n_did = 0;
            cpu_step(&c);
            char why[600] = "";
            int w = 0;
            const int now[6] = { c.pc, c.s, c.a, c.x, c.y, cpu_p(&c) };
            for (int i = 0; i < 6; i++)
                if (now[i] != (i == 5 ? (r[1][5] | 0x20) & ~0x10 : r[1][i]) && !(c.jammed && !i)) w += sprintf(why + w, " %.2s %x not %x", "pcs a x y p " + 2 * i, now[i], r[1][i]);
            for (int i = 0; i < n; i++)
                if (mem[ram[i][0]] != ram[i][1]) w += sprintf(why + w, " [%x] %x not %x", ram[i][0], mem[ram[i][0]], ram[i][1]);
            to("\"cycles\"");
            while (*p != '[') p++;
            p++;
            int k = 0;
            for (; more(); k++) {
                const int a = number(), v = number();
                while (*p != 'r' && *p != 'w') p++;
                const int wr = *p == 'w';
                if (!c.jammed && w < 400 && (k >= n_did || did[k].a != a || did[k].v != v || did[k].w != wr))
                    w += sprintf(why + w, " cycle %d: %x %x, not %x %x", k + 1, did[k].a, did[k].v, a, v);
                while (*p != ']') p++;
                p++;
            }
            if (!c.jammed && c.t != k) w += sprintf(why + w, " %d cycles not %d", c.t, k);
            count++;
            if (w && fails++ < 3) printf("    %.12s:%s\n", name, why);
        }
        const char *base = strrchr(argv[f], '/');
        if (fails || !count) printf("%s: %d of %d wrong\n", base ? base + 1 : argv[f], fails, count);
        bad += fails > 0 || !count;
        free(text);
    }
    return bad != 0;
}
