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
    uint32_t r, i, t, first[2][0x40], dark = 0;
    for (i = 0; i < 0x80; i++) first[i / 0x40][i & 0x3f] = reg[i / 0x40][i & 0x3f] = (uint32_t)rand() << 16 ^ (uint32_t)rand();
    for (t = 0; t < REST_START; t++) assert(!rest_tick(rand() & 1) && !writes);     /* starting: nothing changes, whatever the screen does */
    for (r = 0; r < 3000; r++) {
        dark ^= r > 0;
        if (r) for (i = 0; i < 0x80; i++) first[i / 0x40][i & 0x3f] = reg[i / 0x40][i & 0x3f] = (uint32_t)rand() << 16 ^ (uint32_t)rand();
        assert(rest_tick(dark ? 7u : 0) == 1 && safe());            /* at once with each change of the screen */
        for (i = 0; i < REST_REGS; i++) {               /* nothing else changed; the values from before the first time are kept */
            uint32_t b = rest_reg[i].block, o = rest_reg[i].off / 4;
            assert(reg[b][o] == (first[b][o] & ~rest_reg[i].bits));
            if (!r) assert(rest.was[i] == first[b][o]);
        }
        writes = 0; for (t = 0; t < 50; t++) assert(rest_tick(dark) && !writes);
    }
    reg[0][4] |= 1u; for (t = 0; t < REST_AGAIN; t++) assert(rest_tick(dark));      /* noticed within a minute */
    assert(safe());
    for (i = 0; i < REST_REGS; i++) {                   /* a bit that cannot be cleared: no rest, but look again next time */
        uint32_t b = rest_reg[i].block, o = rest_reg[i].off / 4, low = rest_reg[i].bits & -rest_reg[i].bits;
        fixed[b][o] = low; reg[b][o] |= low; dark ^= 1u;
        assert(!rest_tick(dark) && !rest_tick(dark) && rest.left == 1u << i);
        fixed[b][o] = 0; dark ^= 1u; assert(rest_tick(dark) && safe());
    }
    {   /* reasons */
        static struct rest_log l; uint32_t sum = 0, want[7] = { 0 };
        for (i = 0; i < 7u; i++) { rest_note(&l, 100u + i, 1); want[i] = 1; }
        for (r = 0; r < 100000; r++) { i = (uint32_t)rand() % 12u; rest_note(&l, 100u + i, 2); if (i < 7u) want[i]++; }
        for (i = 0; i < 7u; i++) assert(l.key[i] == 100u + i && l.n[i] == want[i]);
        for (i = 0; i < REST_WHY; i++) sum += l.n[i];
        assert(sum == l.all && l.all == 100007u && l.ticks == 200007u && l.key[7] == 0xfffu && l.n[7]);
    }
    puts("rest OK");
    return 0;
}
