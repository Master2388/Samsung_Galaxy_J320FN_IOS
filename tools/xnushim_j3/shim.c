/*
 * Core (TEXT_BASE) part of the SC9830 XNU shim: only exy_putc and the
 * early console buffer live here so that taps.S can reach exy_putc with a
 * normal Thumb BL.  Everything else is in shim_hw.c in the .drv region.
 *
 * Structure and patch interface follow m0xnu (GPL-3.0), hardware layer is
 * rewritten for the Samsung Galaxy J3 SM-J320FN / Spreadtrum SC9830.
 */
#include <stdint.h>

#define EARLY_MAX 16384

volatile char exy_early_buf[EARLY_MAX];
volatile uint32_t exy_early_len;
void (*volatile exy_fb_putc)(char);
volatile uint32_t exy_fb_ready;

/* fb.c/shim_hw.c are linked in the distant .drv region (>16 MiB away). */
extern void fbcon_attach(uint32_t *va);
extern void fbcon_putc(char c);
extern void j3_ramlog_putc(char c);
void (*volatile exy_ramlog_putc)(char);

extern volatile uint32_t exy_dbg_watch;
void exy_putc(char c);

struct trace_slot { uint32_t caller; uint8_t marker; uint8_t count; uint16_t pad; };
static struct trace_slot trace_seen[16];

/* Called by trace.S core trampolines (safe before .drv is executable).
 * Print the first few occurrences of each distinct (caller, marker) pair
 * as "\n<c> <hex8>", so loops are visible without flooding the console. */
void exy_trace_char(char c, uint32_t caller)
{
    if (!exy_dbg_watch)
        return;
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 16; i++) {
        if (trace_seen[i].caller == caller && trace_seen[i].marker == (uint8_t)c) {
            if (trace_seen[i].count >= 4u)
                return;
            trace_seen[i].count++;
            break;
        }
        if (!trace_seen[i].caller) {
            trace_seen[i].caller = caller;
            trace_seen[i].marker = (uint8_t)c;
            trace_seen[i].count = 1u;
            break;
        }
    }
    exy_putc('\n');
    exy_putc(c);
    exy_putc(' ');
    for (int i = 28; i >= 0; i -= 4)
        exy_putc(hx[(caller >> i) & 15u]);
    exy_putc('\n');
}

void exy_putc(char c)
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr\ncpsid i" : "=r"(cpsr) :: "memory");
    if (!exy_ramlog_putc)
        exy_ramlog_putc = (void (*)(char))((uintptr_t)j3_ramlog_putc | 1u);
    exy_ramlog_putc(c);
    if (!exy_fb_putc) {
        /* The XNU entry MMU patch maps VA=PA 0x9eb00000 (strongly ordered),
         * so the DISPC framebuffer is directly accessible at 0x9eb74000
         * even before XNU's VM / ml_io_map is available. */
        void (*attach)(uint32_t *) =
            (void (*)(uint32_t *))((uintptr_t)fbcon_attach | 1u);
        attach((uint32_t *)0x9eb74000u);
        exy_fb_putc = (void (*)(char))((uintptr_t)fbcon_putc | 1u);
        exy_fb_ready = 1;
    }
    if (exy_fb_putc) {
        exy_fb_putc(c);
    } else {
        uint32_t p = exy_early_len;
        if (p < EARLY_MAX - 1u) {
            exy_early_buf[p] = c;
            exy_early_len = p + 1u;
        }
    }
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}
