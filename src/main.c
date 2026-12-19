/*
 * J3BOOT milestone 1 diagnostic payload for SM-J320FN (SC9830).
 *
 * Runs from boot.img right where the Samsung bootloader would enter the
 * Android kernel, brings up CPU/MMU, GIC, GPTIMER, watchdog and the DISPC
 * scanout window, and reports everything on the panel because there is no
 * UART cable.  The same text is mirrored into a persistent DRAM ring log.
 */
#include <stdint.h>
#include "soc.h"
#include "cpu.h"
#include "log.h"
#include "console/fbcon.h"
#include "lib/printf.h"
#include "lib/string.h"
#include "drivers/clocks.h"
#include "drivers/gic.h"
#include "drivers/timer.h"
#include "drivers/watchdog.h"
#include "drivers/dispc.h"
#include "drivers/emmc.h"

#define J3BOOT_VERSION "m1-diag"

static void draw_static_bars(void)
{
    /* Bottom 26 px are outside the text grid (rows end at y=1253). */
    static const uint32_t colors[7] = {
        FBCON_RED, FBCON_GREEN, FBCON_BLUE, FBCON_WHITE,
        FBCON_YELLOW, FBCON_CYAN, FBCON_MAGENTA
    };
    uint32_t seg = J3_FB_WIDTH / 7u;
    for (uint32_t i = 0; i < 7u; i++) {
        uint32_t w = (i == 6u) ? (J3_FB_WIDTH - i * seg) : seg;
        fbcon_fill_rect(i * seg, 1254, w, 8, colors[i]);
    }
    fbcon_fill_rect(0, 1264, J3_FB_WIDTH, 12, FBCON_BLACK);
}

static void heartbeat(uint32_t step)
{
    /* Moving cyan bar along the bottom edge; proves the main loop runs. */
    fbcon_fill_rect(0, 1264, J3_FB_WIDTH, 12, FBCON_BLACK);
    uint32_t x = (step * 24u) % (J3_FB_WIDTH - 40u);
    fbcon_fill_rect(x, 1264, 40, 12, FBCON_CYAN);
}

static void log_dispc(const char *tag, const struct dispc_snapshot *s)
{
    log_printf("[%s] ctrl=%08x osd=%08x\n", tag, s->ctrl, s->osd_ctrl);
    log_printf("[%s] base=%08x sz=%08x\n", tag, s->osd_base, s->osd_size_xy);
    log_printf("[%s] pitch=%08x dpi=%08x\n", tag, s->osd_pitch, s->dpi_ctrl);
    log_printf("[%s] htim=%08x vtim=%08x\n", tag, s->dpi_h_timing, s->dpi_v_timing);
    log_printf("[%s] dsts=%08x/%08x sts=%08x\n", tag, s->dpi_sts0, s->dpi_sts1, s->sts);
}

void main(void)
{
    /* Draw the first banner as early as possible: if the bootloader leaves
     * the panel on and scans out 0x9eb74000, this appears immediately. */
    fbcon_init();
    fbcon_set_color(FBCON_WHITE, FBCON_BLACK);
    fbcon_puts("\n  J3BOOT " J3BOOT_VERSION " - SM-J320FN\n");
    fbcon_puts("  SC9830 ARMv7 bring-up payload\n");
    fbcon_puts("  bootloader entered us at 0x80008000\n");
    draw_static_bars();

    log_init();
    log_mark("fbcon + ramlog up");
    log_printf("build " __DATE__ " " __TIME__ "\n");

    uint32_t midr = cpu_midr();
    uint32_t mpidr = cpu_mpidr();
    uint32_t sctlr_boot = cpu_sctlr();
    log_printf("CPU MIDR=%08x MPIDR=%08x\n", midr, mpidr);
    log_printf("boot SCTLR=%08x (MMU/caches off?)\n", sctlr_boot);

    cpu_mmu_init();
    log_mark("MMU + caches enabled");
    log_printf("SCTLR=%08x TTBR0=%08x\n", cpu_sctlr(), cpu_ttbr0());

    clocks_init();
    log_mark("clock gates enabled");

    gic_init();
    log_printf("GIC TYPER=%08x DCTLR=%08x\n", gic_read_typer(),
               gic_read_dist_ctlr());
    log_printf("GIC CCTLR=%08x irq60 grp=%u\n", gic_read_cpu_ctlr(),
               gic_irq_group(GIC_ID_TIMER0));

    timer_init();
    uint64_t t0 = timer_us();
    timer_delay_ms(20);
    uint64_t t1 = timer_us();
    log_printf("timer: 20ms wait -> %llu us\n", t1 - t0);
    log_printf("timer raw=%08x ticks=%u\n", timer_raw(), timer_irq_count());

    watchdog_init();
    log_mark("watchdogs armed 15/12/10s");

    struct dispc_snapshot before;
    dispc_capture(&before);
    log_dispc("pre", &before);
    log_printf("clk dispc0=%08x dbi=%08x\n", before.dispc0_cfg, before.dbi_cfg);
    log_printf("clk dpi=%08x aon_eb1=%08x\n", before.dpi_cfg, before.aon_eb1);

    dispc_takeover(J3_FB0_BASE);
    log_mark("DISPC takeover done");
    struct dispc_snapshot after;
    dispc_capture(&after);
    log_dispc("post", &after);

    /* Make sure the timer interrupt actually fires before enabling it. */
    cpu_irq_enable();
    log_mark("IRQs enabled, entering monitor loop");
    log_printf("FB=%08x ramlog=%08x\n", (uint32_t)J3_FB0_BASE,
               (uint32_t)J3_LOG_BASE);

    /* M2: internal eMMC (no microSD).  Runs with IRQs enabled so the
     * watchdog keeps being fed during command polling. */
    emmc_demo();

    uint32_t step = 0;
    uint32_t last_irq = 0;
    uint64_t last_print_us = timer_us();
    for (;;) {
        uint32_t irq = timer_irq_count();
        if (irq != last_irq) {
            last_irq = irq;
            step++;
            heartbeat(step);
        }
        uint64_t now = timer_us();
        if (now - last_print_us >= 5000000ull) {
            last_print_us = now;
            log_printf("t=%us irq=%u raw=%08x\n",
                       (uint32_t)(now / 1000000ull), irq, timer_raw());
        }
        /* Short idle wait; IRQs wake the core. */
        for (volatile uint32_t i = 0; i < 20000u; i++)
            ;
    }
}
