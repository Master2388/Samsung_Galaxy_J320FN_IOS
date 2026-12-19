/*
 * ARM GICv2 driver (distributor 0x12001000, CPU interface 0x12002000).
 *
 * We deliberately preserve the group configuration the bootloader set for
 * each interrupt: depending on whether SBOOT hand-off leaves the core in
 * Secure or Non-secure state, the timer SPI belongs to Group 0 or Group 1.
 * Enabling both groups in the distributor and CPU interface lets the same
 * image work in either state.
 */
#include "gic.h"
#include "../soc.h"

static volatile uint8_t *gicd_byte(uint32_t offset)
{
    return (volatile uint8_t *)(uintptr_t)(GICD_BASE + offset);
}

void gic_enable_irq(uint32_t id)
{
    if (id >= 1020)
        return;
    uint32_t bank = id / 32u;
    uint32_t bit = 1u << (id % 32u);

    /* Clear any stale pending state. */
    mmio_write32(GICD_BASE + GICD_ICPENDR + bank * 4u, bit);
    dsb();

    if (id >= 32u) {
        /* SPI: target CPU0 and level-sensitive (0 in both ICFGR bits). */
        *gicd_byte(GICD_ITARGETSR + id) = 0x01u;
        uint32_t cfg = GICD_BASE + GICD_ICFGR + (id / 16u) * 4u;
        uint32_t shift = (id % 16u) * 2u;
        reg_rmw(cfg, 3u << shift, 0);
    }
    /* Priority: mid-range, valid for both group 0 and group 1. */
    *gicd_byte(GICD_IPRIORITYR + id) = 0x40u;
    dsb();

    mmio_write32(GICD_BASE + GICD_ISENABLER + bank * 4u, bit);
    dsb();
}

void gic_init(void)
{
    /* Enable forwarding for Group 0 and Group 1 (preserve other bits). */
    uint32_t gicd = mmio_read32(GICD_BASE + GICD_CTLR);
    mmio_write32(GICD_BASE + GICD_CTLR, gicd | 0x3u);

    /* CPU interface: allow all priorities and enable both groups. */
    uint32_t gicc = mmio_read32(GICC_BASE + GICC_CTLR);
    mmio_write32(GICC_BASE + GICC_PMR, 0xf0u);
    mmio_write32(GICC_BASE + GICC_CTLR, gicc | 0x3u);
    dsb();

    gic_enable_irq(GIC_ID_TIMER0);
}

uint32_t gic_ack(void)
{
    return mmio_read32(GICC_BASE + GICC_IAR);
}

void gic_eoi(uint32_t iar)
{
    mmio_write32(GICC_BASE + GICC_EOIR, iar);
    dsb();
}

uint32_t gic_read_typer(void)
{
    return mmio_read32(GICD_BASE + GICD_TYPER);
}

uint32_t gic_read_dist_ctlr(void)
{
    return mmio_read32(GICD_BASE + GICD_CTLR);
}

uint32_t gic_read_cpu_ctlr(void)
{
    return mmio_read32(GICC_BASE + GICC_CTLR);
}

uint32_t gic_irq_group(uint32_t id)
{
    uint32_t word = mmio_read32(GICD_BASE + GICD_IGROUPR + (id / 32u) * 4u);
    return (word >> (id % 32u)) & 1u;
}
