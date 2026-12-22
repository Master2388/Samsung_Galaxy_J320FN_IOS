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
void (*volatile exy_console_dump_fn)(char);
void (*volatile exy_panic_snap_fn)(void);

void exy_putc(char c);

/* Called by targeted HFS milestone wrappers in trace.S. */
void exy_mark_char(char c)
{
    exy_putc('<');
    exy_putc(c);
    exy_putc('>');
}

void exy_putc(char c);

/* Two cores share the console's cursor.  Only used once core 1 is started (exclusive accesses need
 * the caches on), and bounded: a panic on one core must still print if the other stopped here. */
volatile uint32_t putc_smp;
static volatile uint32_t putc_lock;
static int putc_trylock(void)
{
    for (uint32_t i = 0; i < 200000u; i++) {
        uint32_t t, r = 1;
        __asm__ volatile("ldrex %0, [%2]\n cmp %0, #0\n bne 1f\n mov %0, #1\n"
                         " strex %1, %0, [%2]\n1: dmb ish\n"
                         : "=&r"(t), "+&r"(r) : "r"(&putc_lock) : "cc", "memory");
        if (!r)
            return 1;
    }
    return 0;
}

void exy_putc(char c)
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr\ncpsid i" : "=r"(cpsr) :: "memory");
    int locked = putc_smp ? putc_trylock() : 0;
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
    if (exy_console_dump_fn)
        exy_console_dump_fn(c);
    if (locked) {
        __asm__ volatile("dmb ish" ::: "memory");
        putc_lock = 0;
    }
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}
