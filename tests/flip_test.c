/* Host test of flip.h: iOS (three buffers, or only two), the chip and a 60 Hz panel, with random times. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define OSD_BASE 0u
#define DPI_CTRL 4u
#define SHDW_OSD_BASE 8u
static uint32_t reg[3], now, done_at, stuck, bufs = 3, waited;
static uintptr_t dispc;
static uint32_t shown = 0x1000u, next_pa, next_seq, next_wait, latch_wait, latch_t0, pace_drawn;
static uint32_t j3_flips[4];
static uint32_t pace_now(void) { return now; }
static int j3_mali_done(uint32_t s) { (void)s; return now >= done_at; }
static void latch_again(void) { }
#include "../tools/xnushim_j3/flip.h"

static uint32_t run(uint32_t draw_max, uint32_t ios_max, int jam)
{
    uint32_t buf[3] = { 0x1000000u, 0x2000000u, 0x3000000u }, n = 0, ask_at = 100, pictures = 0, pending = 0, last = 0, end;
    dispc = (uintptr_t)reg;
    shown = reg[0] = reg[2] = 0x1000u;
    next_pa = latch_wait = next_wait = 0;
    now = 0;
    end = 32768u * 20u;
    for (; now < end; now++) {
        if (now % 546u == 0 && !jam)
            reg[2] = reg[0];                                    /* the panel takes the address over: 60 Hz */
        if (!pending && now >= ask_at) {                        /* iOS hands over the picture it drew in buf[n] */
            assert(buf[n] != reg[2] || jam);                    /* never one the panel is reading */
            next_pa = last = buf[n];
            next_wait = 0;
            done_at = now + rand() % draw_max;
            n = (n + 1u) % bufs;
            pending = 1;
        }
        if (next_pa && now == done_at)
            flip_drawn();
        if (now % 66u == 0 && flip_check() && pending) {
            assert(!next_pa && shown == last);                  /* told iOS "done": it is the one handed over */
            pending = 0;
            pictures++;
            ask_at = now + 33u + rand() % ios_max;
            assert(bufs < 3u || buf[n] != reg[2] || jam);       /* iOS starts drawing here: must be off the panel */
            if (buf[n] == reg[2] && !jam) {                     /* two buffers: the chip must notice, and wait */
                assert(flip_use(buf[n]) == 1u && flip_use(buf[n] + 0x1000u) == 1u && flip_use(shown) == 2u);
                waited++;
                ask_at = now + 546u + rand() % ios_max;
            } else if (!jam)
                assert(flip_use(buf[n]) != 1u);
        }
    }
    (void)stuck;
    return pictures / 20u;
}

int main(void)
{
    uint32_t fast, slow, jam;
    srand(1);
    fast = run(330u, 330u, 0);                                  /* up to 10 ms each */
    assert(j3_flips[1] == 0 && j3_flips[2] == 0);
    slow = run(1300u, 1300u, 0);
    jam = run(330u, 330u, 1);                                   /* the panel never answers: go on after 66 ms */
    assert(fast >= 55u && fast <= 61u && slow > 15u && jam >= 10u && jam < 20u && j3_flips[2] > 0);
    assert(!waited);
    bufs = 2;
    slow = run(330u, 330u, 0);
    assert(waited > 100u && slow >= 25u);
    printf("flip OK (%u, %u, %u pictures a second)\n", fast, slow, jam);
    return 0;
}
