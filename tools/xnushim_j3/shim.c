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

void exy_putc(char c)
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr\ncpsid i" : "=r"(cpsr) :: "memory");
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
