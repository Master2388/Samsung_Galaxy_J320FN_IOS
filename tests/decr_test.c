/* Host test of tools/xnushim_j3/decr.h: one core with its timer, the interrupt controller and the kernel's idle and timer code in small.
 * OLD = 1 throws the waiting interrupt away, as until Run 224; that must show what the phone showed. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TMR_LOAD(n) (0x20u * (n) + 0x00u)
#define TMR_CTL(n)  (0x20u * (n) + 0x08u)
#define TMR_INT(n)  (0x20u * (n) + 0x0cu)
#define GICD_ISPENDR 0x200u
enum { TMR = 0x1000, GIC = 0x8000, IRQ = 60 };
static uintptr_t gicd = GIC;
static uint64_t now;                    /* 1/32 tick of 32768 Hz: about 1 us */
static uint64_t fire;                   /* 0 = stopped */
static uint32_t load, line, latch, old;
static void run(uint32_t us) { now += us; if (fire && now >= fire) { line = 1; fire = 0; } }
#define decr_sync() run(0)
static uint32_t rd(uintptr_t a)
{
    run(rand() % 2);
    if (a == TMR + TMR_INT(0)) return 1u;
    if (a == GIC + GICD_ISPENDR + 4u) return old ? 0 : (line | latch) << (IRQ % 32) | 0x3u;   /* others wait too: not ours */
    assert(0); return 0;
}
static void wr(uintptr_t a, uint32_t v)
{
    run(rand() % 2);
    if (a == TMR + TMR_CTL(0)) { fire = v & 0x80u ? now + load * 32ull : 0; if (!(v & 0x80u)) run(0); }
    else if (a == TMR + TMR_LOAD(0)) load = v;
    else if (a == TMR + TMR_INT(0)) { if (v & 8u) line = 0; }
    else if (a == GIC + GICD_ISPENDR + 4u) { assert(v == 1u << (IRQ % 32)); latch = 1; }
    else assert(0);
}
#include "../tools/xnushim_j3/decr.h"
static uint64_t due[4], every[4];       /* timers of iOS */
static uint64_t worst, served, taken, waits, late_sum;
static uint64_t first(void) { uint64_t m = ~0ull; for (int i = 0; i < 4; i++) if (due[i] < m) m = due[i]; return m; }
static void set_pop(uint64_t when) { uint64_t t = now / 32, w = when / 32; decr_set(TMR, 0, 1u << (IRQ % 32), w <= t + 10 ? 10 : w - t > 32768 ? 32768 : (uint32_t)(w - t)); }
static void interrupts(void)            /* allowed now */
{
    int n = 0;
    while (line | latch) {
        line = latch = 0; taken++; run(5);
        assert(++n < 100);              /* no storm */
        for (int i = 0; i < 4; i++) while (due[i] / 32 <= now / 32) {
            uint64_t l = now > due[i] ? now - due[i] : 0; served++; late_sum += l; if (l > worst) worst = l; due[i] += every[i];
        }
        set_pop(first());
    }
}
static void go(uint32_t o, uint32_t seconds, uint32_t debug_ms)
{
    uint64_t end, dbg;
    old = o; now = 1000; line = latch = 0; worst = served = taken = waits = late_sum = 0; memset(decr_kept, 0, sizeof(decr_kept));
    for (int i = 0; i < 4; i++) { every[i] = 32768ull * 32 / (uint32_t[]){ 1, 3, 7, 10 }[i]; due[i] = now + every[i] + i * 999; }
    end = now + seconds * 32768ull * 32; dbg = now + debug_ms * 1049ull;
    set_pop(first());
    while (now < end) {
        run(3); interrupts();           /* idle loop, interrupts allowed */
        run(4);                         /* masked: cache work, then the wait */
        while (!(line | latch) && now < dbg) { uint64_t n = fire && fire < dbg ? fire : dbg; run(n > now ? (uint32_t)(n - now) : 1); }
        waits++; run(6);
        set_pop(first());               /* the idle routine's end */
        if (now >= dbg) { dbg = now + debug_ms * 1049ull; if (first() < now) latch = 1; }      /* our check: serve what is overdue */
    }
}
int main(void)
{
    go(1, 60, 25);
    printf("before: %llu waits/s, late by %.1f ms at worst, %.1f on average\n", (unsigned long long)waits / 60, worst / 1049., late_sum / 1049. / served);
    assert(waits / 60 > 500 && worst > 15 * 1049);         /* the fault, as on the phone */
    go(0, 600, 25);
    printf("after:  %llu waits/s, late by %.2f ms at worst, %.3f on average\n", (unsigned long long)waits / 600, worst / 1049., late_sum / 1049. / served);
    assert(waits / 600 < 120 && worst < 1049 && decr_kept[0] && !decr_kept[1] && served >= 21 * 599);
    go(0, 600, 1000000);                /* without our debug timer at all */
    assert(worst < 1049 && served >= 21 * 599 && waits / 600 < 60);
    puts("decr OK");
    return 0;
}
