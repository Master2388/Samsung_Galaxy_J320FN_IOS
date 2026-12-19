/*
 * Exception reporter and IRQ dispatch.
 *
 * With no UART cable, an exception must be readable on the panel: the
 * handler paints a black screen with the full register/abort state, logs
 * the same text into the persistent RAM log, and then stays alive by
 * petting the watchdog so the user has time to photograph/read it.
 */
#include <stdint.h>
#include "soc.h"
#include "cpu.h"
#include "console/fbcon.h"
#include "log.h"
#include "drivers/gic.h"
#include "drivers/timer.h"
#include "drivers/watchdog.h"

struct exc_frame {
    uint32_t spsr;
    uint32_t r[13];   /* r0..r12 */
    uint32_t lr;      /* adjusted faulting PC for aborts/undef */
};

static const char *exc_name(uint32_t type)
{
    switch (type) {
    case 1: return "UNDEFINED INSTRUCTION";
    case 2: return "SUPERVISOR CALL";
    case 3: return "PREFETCH ABORT";
    case 4: return "DATA ABORT";
    case 6: return "IRQ (unexpected mode)";
    case 7: return "FIQ";
    default: return "UNKNOWN";
    }
}

void exception_handler_c(const struct exc_frame *f, uint32_t type)
{
    cpu_irq_disable();
    log_set_last_exc(type);

    fbcon_set_color(FBCON_WHITE, FBCON_BLACK);
    fbcon_clear();

    log_printf("\n*** J3BOOT EXCEPTION ***\n");
    log_printf("type=%u %s\n", type, exc_name(type));
    log_printf("PC=%08x SPSR=%08x\n", f->lr, f->spsr);
    log_printf("DFSR=%08x DFAR=%08x\n", cpu_dfsr(), cpu_dfar());
    log_printf("IFSR=%08x IFAR=%08x\n", cpu_ifsr(), cpu_ifar());
    log_printf("ADFSR=%08x\n", cpu_adfsr());
    log_printf("SCTLR=%08x TTBR0=%08x\n", cpu_sctlr(), cpu_ttbr0());
    for (int i = 0; i < 12; i += 2)
        log_printf("r%d=%08x r%d=%08x\n", i, f->r[i], i + 1, f->r[i + 1]);
    log_printf("r12=%08x\n", f->r[12]);
    log_printf("watchdog fed; halted.\n");

    for (;;) {
        watchdog_feed();
        for (volatile uint32_t i = 0; i < 2000000u; i++)
            ;
    }
}

void irq_dispatch_c(void)
{
    for (uint32_t n = 0; n < 16u; n++) {
        uint32_t iar = gic_ack();
        uint32_t id = iar & 0x3ffu;
        if (id >= 1020u)
            break;
        if (id == GIC_ID_TIMER0)
            timer_irq_handler();
        gic_eoi(iar);
    }
}
