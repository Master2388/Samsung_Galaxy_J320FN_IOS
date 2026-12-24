/* Host test of chip.h: a graphics chip whose registers hang the phone when it has no power, is held in reset or was not switched on inside. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define PPS 2u
#define WORK_PA 0x9d000000u
enum { GPU = 0x10000000, APB = 0x20000000, PMU = 0x30000000 };
static uintptr_t gpu = GPU;
volatile uint32_t j3_mali_stat[8], j3_mali_perf[10];
static uint64_t now;                    /* 1/32768 s, in 1/64 */
static uint64_t on_at;
static uint32_t forced, reset, inside, clk, mmu[3], limit[2], raw, dead, no_power, deaf, touched;
static int powered(void) { return !forced && !no_power && now >= on_at; }
static uint32_t ticks(void) { now += 8; return (uint32_t)(now >> 6); }
static void iosleep(uint32_t ms) { now += (uint64_t)ms * 33u * 64u * (1u + (uint32_t)rand() % 8u); }     /* often late */
static void alive(void) { touched++; assert(powered() && !reset); }     /* else the bus never answers */
static uint32_t rd(uintptr_t a)
{
    now += 4;
    if (a >= PMU) return a - PMU == 0xbcu ? (powered() ? 0 : 7u << 24) | 0x70077000u : 0;
    if (a >= APB) { alive(); return clk; }
    alive();
    a -= GPU;
    if (a == 0x2008u) return inside ^ 7u;
    if (a == 0x2010u) return raw;
    assert(inside == 7u);
    if (a >= 0x3000u && a < 0x6000u) return (a & 0xfffu) == 4u ? mmu[(a >> 12) - 3u] : 0;
    if ((a & 0x1fffu) == 0x1008u) return 1u << 4;
    if ((a & 0x1fffu) == 0x1088u) return dead ? 0 : limit[a >= 0xa000u];
    return 0;
}
static void wr(uintptr_t a, uint32_t v)
{
    now += 4;
    if (a >= PMU) {
        a -= PMU;
        if (a == 0x1020u) { assert(v == 1u << 25); if (!forced) { assert(reset); forced = 1; inside = 0; mmu[0] = mmu[1] = mmu[2] = 0; } }
        else if (a == 0x2020u) { assert(v == 1u << 25 && reset); if (forced) { forced = 0; on_at = now + 64u * ((uint32_t)rand() % 300u); } }
        else if (a == 0x10b0u) { assert(v == 1u << 4); reset = 1; }
        else if (a == 0x20b0u) { assert(v == 1u << 4 && powered()); reset = 0; }
        else assert(0);
        return;
    }
    if (a >= APB) { alive(); clk = v; return; }
    alive();
    a -= GPU;
    if (a == 0x2000u) { inside |= v; raw = !deaf; return; }
    if (a == 0x2018u) { raw = 0; return; }
    if (a == 0x200cu || a == 0x201cu) return;
    assert(inside == 7u);
    if (a >= 0x3000u && a < 0x6000u && (a & 0xfffu) == 8u) mmu[(a >> 12) - 3u] = v == 0;
    if ((a & 0x1fffu) == 0x1088u) limit[a >= 0xa000u] = v;
}
#include "../tools/xnushim_j3/chip.h"
static int works(void) { return powered() && !reset && inside == 7u && mmu[0] && mmu[1] && mmu[2] && !limit[0] && !limit[1] && (clk & 7u) == CLK_LOW; }
int main(void)
{
    uint32_t i, n;
    apb = APB; pmu = PMU; inside = 7u;
    for (i = 0; i < 3000; i++) {
        chip_sleep();
        assert(chip_off && forced && reset && (j3_chip_log >> 16) == i + 1u);
        n = touched; chip_sleep(); assert(touched == n && (j3_chip_log >> 16) == i + 1u);          /* once is enough */
        if (rand() & 1) iosleep(1u + (uint32_t)rand() % 3000u);                          /* wakes after any time, also at once */
        assert(!chip_wake() && !chip_off && !stuck && works());
        n = touched; assert(!chip_wake() && touched == n);
        assert(!chip_restart() && works());                                              /* the restart of Run 208, never needed on the phone */
    }
    chip_sleep(); no_power = 1;                 /* no power at all: never touched, asked again with the next job, then fine */
    for (i = 0; i < 5; i++) { n = touched; assert(chip_wake() && chip_off); set_clock(CLK_HIGH); clock_step(0); clock_step(1); assert(touched == n); }
    no_power = 0; assert(!chip_wake() && works());
    chip_sleep(); dead = 1;                     /* power, but a pixel core does not answer */
    for (i = 0; i < 5; i++) assert(chip_wake() && chip_off && !stuck);
    dead = 0; assert(!chip_wake() && works());
    chip_sleep(); deaf = 1; assert(chip_wake() && chip_off); deaf = 0; assert(!chip_wake() && works());
    clock_step(0); assert((clk & 7u) == CLK_HIGH); chip_sleep(); clock_step(0); assert(!chip_wake() && works());
    clock_step(1); clock_step(0); assert((clk & 7u) == CLK_LOW);     /* a failed job: slow for good */
    no_power = 1; assert(chip_restart() && stuck && chip_off); clock_step(1); no_power = 0; assert(!chip_wake() && !stuck && works());
    dead = 1; assert(chip_restart() && stuck); n = (j3_chip_log >> 16); chip_sleep(); assert((j3_chip_log >> 16) == n);      /* a sick chip is not put to sleep */
    dead = 0; assert(!chip_restart() && !stuck && works());
    assert((j3_chip_log >> 12 & 15u) == 11u && (j3_chip_log & 0xfffu) > 0);     /* 5 + 5 + 1 failures above */
    puts("chip OK");
    return 0;
}
