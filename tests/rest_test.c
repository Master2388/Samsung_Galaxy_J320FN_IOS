/* Host test of tools/xnushim_j3/rest.h */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t reg[2][0x40], fixed[2][0x40], writes;
static uint32_t rest_rd(uint32_t b, uint32_t off) { assert(b < 2 && off < 0x100 && !(off & 3)); return reg[b][off / 4]; }
static void rest_wr(uint32_t b, uint32_t off, uint32_t v);
#include "../tools/xnushim_j3/rest.h"
static void rest_wr(uint32_t b, uint32_t off, uint32_t v)
{
    uint32_t i, ok = 0;
    assert(off >= REST_CLR); off -= REST_CLR; writes++;
    for (i = 0; i < REST_REGS; i++) ok |= rest_reg[i].block == b && rest_reg[i].off == off && rest_reg[i].bits == v;
    assert(ok);                         /* only the listed bits of the listed registers */
    reg[b][off / 4] &= ~(v & ~fixed[b][off / 4]);
}
static int safe(void) { uint32_t i; for (i = 0; i < REST_REGS; i++) if (reg[rest_reg[i].block][rest_reg[i].off / 4] & rest_reg[i].bits) return 0; return 1; }
int main(void)
{
    uint32_t start[3] = { 0, 0xffffff00u, 0x7fffff00u }, r, i, t, now, first[2][0x40];
    for (r = 0; r < 3000; r++) {
        for (i = 0; i < 0x80; i++) first[i / 0x40][i & 0x3f] = reg[i / 0x40][i & 0x3f] = (uint32_t)rand() << 16 ^ (uint32_t)rand();
        now = start[r % 3];
        for (t = 0; t < 20; t++, now += 546) assert(!rest_tick(0, now));
        writes = 0;
        for (t = 0; t * 546u < REST_DELAY; t++, now += 546) { assert(!rest_tick(1, now) && !writes); }
        now += 546; assert(rest_tick(1, now) == 1 && safe());
        for (i = 0; i < REST_REGS; i++) {               /* nothing else changed; the values from before the first time are kept */
            uint32_t b = rest_reg[i].block, o = rest_reg[i].off / 4;
            assert(reg[b][o] == (first[b][o] & ~rest_reg[i].bits));
            if (!r) assert(rest.was[i] == first[b][o]);
        }
        now += 0x7fffffffu; assert(rest_tick(1, now)); now += 0x7fffffffu; assert(rest_tick(1, now));   /* dark for days */
        now += 546; assert(!rest_tick(0, now)); now += 546; assert(!rest_tick(1, now));                 /* a short look: waits again */
        now += 546; assert(!rest_tick(1, now)); assert(!rest_tick(0, now));
    }
    for (i = 0; i < REST_REGS; i++) {                   /* a bit that cannot be cleared: never rest, but look again next time */
        uint32_t b = rest_reg[i].block, o = rest_reg[i].off / 4, low = rest_reg[i].bits & -rest_reg[i].bits;
        fixed[b][o] = low; reg[b][o] |= low; now = 5;
        rest_tick(0, now); rest_tick(1, now); now += REST_DELAY; assert(!rest_tick(1, now) && !rest_tick(1, now + 9) && rest.left == 1u << i);
        fixed[b][o] = 0; rest_tick(0, now); rest_tick(1, now); now += REST_DELAY; assert(rest_tick(1, now) && safe());
    }
    puts("rest OK");
    return 0;
}
