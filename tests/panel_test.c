/* Host test of panel.h: a panel that follows the rules of its data sheet, a DSI host that sends between pictures, and a user who presses
 * the button at random times. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t level, shown_n = 0x111u, open_, pend, sets, now, reg[0x80 / 4], fifo[6], nfifo, data[8], ndata, jam, last_cmd, asleep, lit = 1, slept;
static uint64_t clock64 = 1u << 20, last_at, woke_at, went_at;  /* the panel's own clock never goes round */
static uint32_t dsi_rd(uint32_t o)
{
    if (o == 0x74u)
        return (nfifo ? 0 : 1u) | (nfifo == 6u ? 2u : 0) | (ndata ? 0 : 4u) | (ndata > 6u ? 8u : 0) | 0x10u;
    return reg[o / 4];
}
static void dsi_wr(uint32_t o, uint32_t v)
{
    if (o == 0x6cu) {
        assert(nfifo < 6u && ((v & 0xffu) == 5u ? !(v >> 16) : (v & 0xffu) == 0x15u ? v >> 8 == 0x3f7u : (v & 0xffu) == 0x39u));
        assert(reg[0x38 / 4] == 0x3f02u + 0x8000u && (reg[0x68 / 4] >> 16 & 0xbu) == 0xbu && reg[0x18 / 4] >> 16 >= 16u);
        fifo[nfifo++] = v;
        return;
    }
    if (o == 0x70u) {
        assert(ndata < 8u);
        data[ndata++] = v;
        return;
    }
    assert(o == 0x18u || o == 0x38u || o == 0x68u);
    reg[o / 4] = v;
}
#include "../tools/xnushim_j3/panel.h"
#define MS(n) ((n) * 32768u / 1000u)
static void frame(void)                 /* the gap between two pictures: one command goes out */
{
    uint32_t c, i, type;
    uint64_t gap = clock64 - last_at;
    if (jam || !nfifo)
        return;
    c = fifo[0] >> 8 & 0xffu;
    type = fifo[0] & 0xffu;
    if (type == 0x39u) {                   /* long: its data must be there, whole */
        uint32_t w = (c + 3u) / 4u, d0 = data[0], d1 = data[1], k;
        assert(ndata >= w && !asleep);
        for (k = w; k < ndata; k++) data[k - w] = data[k];
        ndata -= w;
        if (c == 3u) { assert(d0 == 0x5a5af0u ? !open_ : d0 == 0xa5a5f0u && open_); open_ = !open_; }
        else { assert(c == 6u && open_ && (d0 & 0xffu) == 0xb2u && d0 >> 24 == 0x28u && d1 == 0x0a00u);
               pend = (d0 >> 8 & 0xffu) << 8 | (d0 >> 16 & 0xffu); assert(pend >= 0xfu && pend <= 0x4eeu); }
        for (k = 1, nfifo--; k <= nfifo; k++) fifo[k - 1] = fifo[k];
        return;
    }
    if (type == 0x15u) { assert(open_); shown_n = pend; sets++; }
    for (i = 1, nfifo--; i <= nfifo; i++)
        fifo[i - 1] = fifo[i];
    if (type == 0x15u) return;
    if (c == 0x28u) { assert(lit && !asleep && !open_); lit = 0; }
    else if (c == 0x10u) { assert(!lit && !asleep && gap >= MS(19) && clock64 - woke_at >= MS(119)); asleep = 1; slept++; shown_n = 0x111u; went_at = clock64; }
    else if (c == 0x11u) { assert(asleep && clock64 - went_at >= MS(119)); asleep = 0; woke_at = clock64; }
    else if (c == 0x29u) {
        uint32_t early = asleep || (clock64 - woke_at < MS(119) && last_cmd != 0x28u);
        assert(panel.broken || (!early && !lit));               /* only after a failure may it come too early, and then it has no effect */
        assert(early || panel.broken || !level || shown_n != 0x111u);          /* Run 219: lit with its own brightness first, a flash */
        lit |= !early;
    }
    else assert(0);
    last_cmd = c; last_at = clock64;
}
static void start(uint32_t at)
{
    memset(&panel, 0, sizeof(panel)); memset(reg, 0, sizeof(reg));
    reg[0] = 0x3132312au; reg[0x38 / 4] = 0x3f02u;
    level = ndata = open_ = sets = 0; shown_n = 0x111u;
    nfifo = jam = asleep = slept = last_cmd = 0; lit = 1; now = at; last_at = woke_at = went_at = clock64 - 100000u;
}
static void run(uint32_t want, uint32_t ms)
{
    uint64_t t, end = (uint64_t)ms * 32768u / 1000u;
    for (t = 0; t < end; t += 546u, now += 546u, clock64 += 546u) { panel_tick(want, level, now); frame(); }
}
int main(void)
{
    uint32_t i, k, starts[3] = { 0, 0x7fffff00u, 0xffffff00u };
    for (k = 0; k < 3; k++) {
        start(starts[k]);
        run(1, 1000); assert(lit && !panel.sleeps && !nfifo);
        run(0, 900); assert(lit && !slept);                     /* a short black moment changes nothing */
        run(1, 100); run(0, 1300); assert(asleep && !lit && slept == 1);
        run(1, 260); assert(!asleep && lit);                    /* on again within 0.26 s */
        run(0, 1030); run(1, 100); assert(lit);                  /* changed his mind */
        assert(!sets && shown_n == 0x111u);                     /* iOS said nothing: left as it was */
        level = 1025; run(1, 200); assert(shown_n == 0xfu && sets == 1);
        level = 1; run(1, 200); assert(shown_n == 0x4eeu && sets == 2);
        run(1, 3000); assert(sets == 2);
        run(0, 2000); level = 513; run(0, 300); assert(sets == 2 && asleep);
        run(1, 500); assert(sets == 3 && lit && shown_n == panel_dark_lines(513));
        for (i = 0; i < 20000; i++, level = rand() % 3 ? level : 1u + (uint32_t)rand() % 1025u)
            run(rand() & 1u, (uint32_t)rand() % 2300u);
        run(1, 1000); assert(lit && !asleep && !panel.broken && !panel.fails && slept > 1000 && !open_ && !ndata && shown_n == panel_dark_lines(level));
        run(0, 2000); assert(asleep);
        for (i = 0; i < 9; i++) {                               /* asleep, then lit, for many hours: the clock goes round */
            run(i & 1u, 2000u); assert(asleep == !(i & 1u));
            run(i & 1u, 65000000u);
            assert(asleep == !(i & 1u) && lit == (i & 1u));
        }
    }
    for (i = 1; i < 1025; i++) assert(panel_dark_lines(i) >= panel_dark_lines(i + 1u));
    start(5); level = 9; jam = 1; run(1, 2000); assert(panel.broken && nfifo <= 6u);   /* stuck while dimming: no second try */
    level = 99; run(1, 1500); jam = 0; run(1, 3000); assert(lit && !nfifo && !open_ && sets == 1);
    run(0, 2000); assert(lit);
    for (i = 0; i < 60; i++) {                                  /* the host stops at any moment of waking: late, but it wakes */
        start(5); level = 7; run(1, 300); run(0, 2000); assert(asleep);
        run(1, i * 17u); jam = 1; run(1, 2500); jam = 0; run(1, 3000);
        assert(lit && !asleep && !nfifo && !ndata && !open_);
        k = (uint32_t)panel.broken; run(0, 2000); assert(k ? lit : asleep);
    }
    start(5); jam = 1; run(0, 3000);                            /* the host sends nothing: the panel stays lit, and no second try */
    assert(lit && panel.broken && panel.fails && nfifo <= 3u);
    jam = 0; run(1, 2500); assert(lit && !asleep); run(0, 2000); assert(lit && !asleep && !nfifo);
    start(5); run(0, 2000); assert(asleep); jam = 1; run(1, 2000); jam = 0; run(1, 2500); assert(lit && !asleep);       /* late, but it wakes */
    run(0, 5000); assert(lit && !asleep);                       /* and is only black from then on */
    start(5); reg[0] = 0x3133302au; level = 5; run(1, 500); run(0, 2000); assert(lit && !nfifo && !ndata && panel.broken);
    start(5); reg[0x34 / 4] = 1; run(0, 2000); assert(lit && !nfifo && panel.broken);
    puts("panel OK");
    return 0;
}
