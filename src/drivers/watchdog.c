/*
 * SC9830 watchdog trio (drivers/watchdog/sprd_wdt_sys.c):
 *   - chip watchdog on the ADI bus at 0x40038040,
 *   - AP watchdog at 0x40290000,
 *   - Cortex-A7 watchdog at 0x40310000.
 *
 * All three run from 32.768 kHz.  Linux starts them with margins of
 * 15 s / 12 s / 10 s (CA7 early-warning IRQ at 1 s) and reloads them from
 * a feeder thread.  We do the same from the 100 Hz timer tick (every
 * ~320 ms) and from the exception halt loop.
 */
#include "watchdog.h"
#include "../soc.h"

static uint32_t chip_margin_s = 15u;
static uint32_t ap_margin_s = 12u;
static uint32_t ca7_margin_s = 10u;
static uint32_t ca7_irq_margin_s = 1u;

void watchdog_set_margins(uint32_t chip_s, uint32_t ap_s,
                          uint32_t ca7_s, uint32_t ca7_irq_s)
{
    chip_margin_s = chip_s;
    ap_margin_s = ap_s;
    ca7_margin_s = ca7_s;
    ca7_irq_margin_s = ca7_irq_s;
}

static uint32_t ticks_for(uint32_t seconds)
{
    return seconds * WDT_CLK_HZ;
}

static uint32_t ca7_early_ticks(void)
{
    if (ca7_irq_margin_s == 0u || ca7_irq_margin_s >= ca7_margin_s)
        return ticks_for(ca7_margin_s);
    return ticks_for(ca7_margin_s - ca7_irq_margin_s);
}

/* ---- ADI bus access (drivers/platform/sprd/adi.c, SCX35 block) ---- */
static void adi_wait_fifo_empty(void)
{
    for (uint32_t i = 0; i < 2000u; i++) {
        if (mmio_read32(ADI_FIFO_STS) & ADI_FIFO_EMPTY)
            return;
    }
}

static void adi_write16(uint32_t addr, uint16_t val)
{
    adi_wait_fifo_empty();
    /* adi.c __adi_write(): 32-bit store carrying the 16-bit ADI payload */
    mmio_write32(addr, (uint32_t)val);
    adi_wait_fifo_empty();
}

/* ---- AP / CA7 watchdogs ---- */
static void wdt_load_ap(uint32_t base, uint32_t ticks)
{
    mmio_write32(base + WDT_LOAD_HIGH, (ticks >> 16) & 0xffffu);
    mmio_write32(base + WDT_LOAD_LOW, ticks & 0xffffu);
    for (uint32_t i = 0; i < 10000u; i++) {
        if (!(mmio_read32(base + WDT_INT_RAW) & WDT_LOAD_BUSY_BIT))
            break;
    }
}

static void wdt_load_ca7(uint32_t base, uint32_t ticks, uint32_t irq_ticks)
{
    mmio_write32(base + WDT_LOAD_HIGH, (ticks >> 16) & 0xffffu);
    mmio_write32(base + WDT_LOAD_LOW, ticks & 0xffffu);
    mmio_write32(base + WDT_IRQ_LOAD_HIGH, (irq_ticks >> 16) & 0xffffu);
    mmio_write32(base + WDT_IRQ_LOAD_LOW, irq_ticks & 0xffffu);
    for (uint32_t i = 0; i < 10000u; i++) {
        if (!(mmio_read32(base + WDT_INT_RAW) & WDT_LOAD_BUSY_BIT))
            break;
    }
}

static void chip_wdt_reload(void)
{
    uint32_t ticks = ticks_for(chip_margin_s);
    adi_write16(ANA_WDG_BASE + WDT_LOCK, WDT_UNLOCK_KEY);
    adi_write16(ANA_WDG_BASE + WDT_LOAD_HIGH, (ticks >> 16) & 0xffffu);
    adi_write16(ANA_WDG_BASE + WDT_LOAD_LOW, ticks & 0xffffu);
}

void watchdog_init(void)
{
    /* Clock gates used by the watchdog driver (sprd_wdt_sys.h). */
    reg_set(REG_AON_APB_APB_EB0, BIT_AP_WDG_EB | BIT_ADI_EB);
    reg_set(REG_AON_APB_APB_EB1, BIT_CA7_WDG_EB);
    reg_set(REG_AON_APB_APB_RTC_EB, BIT_AP_WDG_RTC_EB | BIT_CA7_WDG_RTC_EB);
    dsb();

    /* Chip watchdog: keep the existing enable state, just reload it. */
    chip_wdt_reload();

    /* AP watchdog (0x40290000) */
    mmio_write32(AP_WDT_BASE + WDT_LOCK, WDT_UNLOCK_KEY);
    reg_set(AP_WDT_BASE + WDT_CTRL, WDT_CTRL_NEW_VER);
    wdt_load_ap(AP_WDT_BASE, ticks_for(ap_margin_s));
    reg_set(AP_WDT_BASE + WDT_CTRL, WDT_CTRL_CNT_EN | WDT_CTRL_RST_EN);

    /* Cortex-A7 watchdog (0x40310000), with early interrupt warning. */
    mmio_write32(CA7_WDT_BASE + WDT_LOCK, WDT_UNLOCK_KEY);
    reg_set(CA7_WDT_BASE + WDT_CTRL, WDT_CTRL_NEW_VER);
    wdt_load_ca7(CA7_WDT_BASE, ticks_for(ca7_margin_s), ca7_early_ticks());
    reg_set(CA7_WDT_BASE + WDT_CTRL,
            WDT_CTRL_CNT_EN | WDT_CTRL_RST_EN | WDT_CTRL_INT_EN);
}

void watchdog_feed(void)
{
    chip_wdt_reload();
    wdt_load_ap(AP_WDT_BASE, ticks_for(ap_margin_s));
    wdt_load_ca7(CA7_WDT_BASE, ticks_for(ca7_margin_s), ca7_early_ticks());
}
