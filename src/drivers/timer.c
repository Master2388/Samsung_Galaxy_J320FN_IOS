/*
 * SC9830 timers (drivers/platform/sprd/timer_sc8830.c).
 *
 * GPTIMER0 runs from a fixed 32.768 kHz clock:
 *   timer 0: 100 Hz periodic interrupt, GIC ID 60 (SPI 28 in the DTS).
 *   timer 1: free-running 32-bit up counter ("clocksource" in Linux; the
 *            hardware counter counts down from 0xffffffff, Linux inverts it).
 */
#include "timer.h"
#include "watchdog.h"
#include "../soc.h"

static uint32_t clocksrc_start;
static volatile uint32_t irq_ticks;

void timer_init(void)
{
    /* Gate on the always-on timer block, AP system counter and GPTIMER0. */
    reg_set(REG_AON_APB_APB_EB0, BIT_AON_TMR_EB | BIT_AP_SYST_EB | BIT_AP_TMR0_EB);
    dsb();

    /* Event timer: periodic 100 Hz, interrupt enabled. Sequence from
     * timer_sc8830.c __gptimer_set_mode(CLOCK_EVT_MODE_PERIODIC). */
    mmio_write32(TMR_CTL(TIMER_EVENT_ID), TMR_DISABLE | TMR_MODE_PERIODIC);
    mmio_write32(TMR_INT(TIMER_EVENT_ID), TMR_INT_CLR);
    mmio_write32(TMR_LOAD(TIMER_EVENT_ID), GPTIMER_TICK_LOAD);
    mmio_write32(TMR_CTL(TIMER_EVENT_ID), TMR_ENABLE | TMR_MODE_PERIODIC);
    mmio_write32(TMR_INT(TIMER_EVENT_ID), TMR_INT_EN);

    /* Free-running timebase on timer 1 (timer_sc8830.c clocksource init). */
    mmio_write32(TMR_INT(TIMER_CLOCKSRC_ID), 0);
    mmio_write32(TMR_CTL(TIMER_CLOCKSRC_ID),
                 TMR_DISABLE | TMR_NEW | TMR_MODE_PERIODIC);
    mmio_write32(TMR_LOAD(TIMER_CLOCKSRC_ID), 0xffffffffu);
    mmio_write32(TMR_CTL(TIMER_CLOCKSRC_ID), TMR_NEW | TMR_MODE_PERIODIC);
    mmio_write32(TMR_CTL(TIMER_CLOCKSRC_ID),
                 TMR_ENABLE | TMR_NEW | TMR_MODE_PERIODIC);

    clocksrc_start = timer_raw();
    irq_ticks = 0;
}

uint32_t timer_raw(void)
{
    /* Linux clocksource: return ~readl(TIMER_CNT_RD(e_cpu, SOURCE_TIMER)). */
    return ~mmio_read32(TMR_CNT_RD(TIMER_CLOCKSRC_ID));
}

uint64_t timer_us(void)
{
    uint32_t elapsed = timer_raw() - clocksrc_start;
    /* 1e6 / 32768 = 15625 / 512 exactly. */
    return ((uint64_t)elapsed * 15625ull) >> 9;
}

void timer_delay_us(uint32_t us)
{
    /* ticks = ceil(us * 32768 / 1e6) = ceil(us * 4295 / 2^17) */
    uint32_t ticks = (uint32_t)((((uint64_t)us * 4295ull) + 131071ull) >> 17);
    if (us && ticks == 0)
        ticks = 1;
    uint32_t start = timer_raw();
    /* Bounded loop: a dead timer must not hang bring-up before the watchdog
     * is armed; the caller still gets diagnostics and can continue. */
    for (uint32_t spins = 0;
         (uint32_t)(timer_raw() - start) < ticks && spins < 50000000u;
         spins++)
        ;
}

void timer_delay_ms(uint32_t ms)
{
    if (ms > 4000u) {
        /* keep us * 1000 inside 32 bits */
        while (ms > 4000u) {
            timer_delay_us(4000000u);
            ms -= 4000u;
        }
    }
    if (ms)
        timer_delay_us(ms * 1000u);
}

void timer_irq_handler(void)
{
    /* Acknowledge exactly like Linux's __gptimer_interrupt(): read INT,
     * OR in the clear bit and write it back.  (The register read does not
     * necessarily mirror the enable bit written by init.) */
    uint32_t v = mmio_read32(TMR_INT(TIMER_EVENT_ID));
    mmio_write32(TMR_INT(TIMER_EVENT_ID), v | TMR_INT_CLR);
    irq_ticks++;
    if ((irq_ticks % 32u) == 0)
        watchdog_feed();
}

uint32_t timer_irq_count(void)
{
    return irq_ticks;
}
