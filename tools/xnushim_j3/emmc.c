/*
 * XNU memdev backend for the SM-J320FN internal eMMC (Spreadtrum sdhost-3.0
 * at 0x20600000), replacing the previous Exynos dw_mmc glue.
 *
 * md0 (root, read-only) reads GPT partition SYSTEM from exy_emmc_lba;
 * md1 (/private/var, read-write) is created on first I/O at exy_var_lba
 * for exy_var_sectors 512-byte sectors (GPT userdata).
 *
 * This file is linked into the .drv region (disabled VXE kext __text),
 * which XNU has mapped executable by the time IOFindBSDRoot performs the
 * first root-device I/O.  Polled SDMA transfers into the uncached identity
 * window at 0x9fe00000 (mapped by the XNU entry-page-table stub), so no
 * D-cache maintenance is needed.  Uses GPTIMER0 timer1 for timeouts.
 */
#include <stdint.h>
#include "font8x8.h"

/* ---- XNU kernel KPI addresses (iPhone4,1 9.3.5 13G36 n94) ---- */
typedef void *buf_t;
#define buf_map       ((int (*)(buf_t, void **))0x800dad01)
#define buf_unmap     ((int (*)(buf_t))0x800dad55)
#define buf_biodone   ((void (*)(buf_t))0x800db15d)
#define buf_seterror  ((void (*)(buf_t, int))0x800da991)
#define buf_setresid  ((void (*)(buf_t, uint32_t))0x800daa0d)
#define buf_count     ((uint32_t (*)(buf_t))0x800da9f9)
#define buf_blkno     ((int64_t (*)(buf_t))0x800dac91)
#define buf_flags     ((int32_t (*)(buf_t))0x800da9cd)
#define buf_device    ((uint32_t (*)(buf_t))0x800dacb9)
#define mdevstrategy  ((void (*)(buf_t))0x800d4461)
#define MDEV_SECSIZE(minor) (*(volatile uint32_t *)(0x8043d2bc + 0x24 * (minor) + 0x10))
#define B_READ        0x1

/* memdev.c mdevadd for md1, as inlined in IOFindBSDRoot (0x8037b584):
 * mdev[1] and the block node only; the char node's mdevrw would copy RAM
 * at mdev.base, not the eMMC. */
#define MDEV(minor)       ((volatile uint32_t *)(0x8043d2bc + 0x24 * (minor)))
#define MDEV_BMAJOR       (*(volatile int *)0x80403be0)
#define devfs_make_node   ((void *(*)(uint32_t, int, uint32_t, uint32_t, int, const char *, ...))0x80111c35)
static const char md_node_fmt[] = "md%d";

#define shim_iolock_alloc   ((void *(*)(void))0x8032969d)
#define shim_iolock_mach    ((void *(*)(void *))0x80329749)
#define shim_lck_mtx_lock   ((void (*)(void *))0x800c2ae9)
#define shim_lck_mtx_unlock ((void (*)(void *))0x800c2b79)

extern volatile uint32_t exy_fiq_sample[8];
extern volatile uint32_t exy_fiq_dbg[24];
extern volatile uint32_t exy_fiq_id;
extern volatile uint32_t exy_dbg_watch;
extern volatile uint32_t exy_display_active;
extern volatile uint32_t exy_diag_fast;
extern uintptr_t gicd, gicc, syscnt;
void (*volatile exy_panic_entry_fn)(uint32_t, uint32_t, uint32_t);
volatile uint32_t exy_fiq_regs[8];
static volatile uint32_t fiq_prev_pc, fiq_prev_lr, fiq_prev_spsr;
static volatile uint32_t fiq_prev_thread, fiq_prev_timer;
#ifndef FIQ_RING_META
#define FIQ_RING_BASE      0x9ff40000u
#define FIQ_RING_META      0x9ff41000u
#define FIQ_WIN_BASE       0x9ff50000u
#define FIQ_RING_MAGIC     0x4a334652u
#define FIQ_RING_SLOTS     64u
#define FIQ_WIN_SLOTS      160u
#define FIQ_RING_WORDS     16u
#define FIQ_WIN_START      (85u * 32768u)
#define FIQ_WIN_END        (125u * 32768u)
#define FIQ_HIGH_START     (108u * 32768u)
#define FIQ_HIGH_END       (121u * 32768u)
#define FIQ_SHA_BASE       0x9ff60000u
#define FIQ_GAP_BASE       0x9ff61000u
#endif
static void (*volatile emmc_putc)(char);
static void puts_(const char *s);
static void puthex_(uint32_t v);
static void putdec_(uint32_t v);
static void fiq_count_other(uint32_t id);
static void fiq_record_sample(void);
static void fiq_maybe_persist(void);
static void sh_map_high(void);
static inline uint32_t ticks_now(void);


/* Draw a fixed non-scrolling status strip (y=1250..1265, between the
 * text console rows and the heartbeat block at y=1268) directly from FIQ.
 * No console scrolling / shared cursor state, so no recursion. */
extern uint32_t exy_ncpus;
extern uintptr_t gicd;
extern volatile uint32_t exy_smp_status[4], exy_core1_sample[2], exy_apt_ticks;
extern volatile uint32_t disp_swaps;    /* disp.c */
extern volatile uint32_t j3_dark;       /* disp.c: screen off */
extern volatile uint32_t exy_rest;      /* smp.c: idle cores rest */
static void fb_status(const char *s)
{
    if (j3_dark)
        return;
    volatile uint32_t *fb = (volatile uint32_t *)0x9eb74000u;
    volatile uint32_t *base = fb + 1250u * 720u;
    for (uint32_t y = 0; y < 16u; y++)
        for (uint32_t x = 14u; x < 706u; x++)
            base[y * 720u + x] = 0xff000000u;
    for (uint32_t i = 0; i < 38u && s[i]; i++) {
        char ch = s[i];
        if (ch < 0x20 || ch > 0x7e)
            ch = '?';
        const uint8_t *g = j3_font8x8[(int)ch - 0x20];
        uint32_t x0 = 14u + i * 18u;
        for (uint32_t gy = 0; gy < 8u; gy++) {
            uint8_t bits = g[gy];
            for (uint32_t gx = 0; gx < 8u; gx++) {
                uint32_t color = (bits & (1u << gx)) ? 0xffe0e0e0u : 0xff000000u;
                for (uint32_t sy = 0; sy < 2u; sy++) {
                    volatile uint32_t *p = base + (gy * 2u + sy) * 720u + x0 + gx * 2u;
                    p[0] = color;
                    p[1] = color;
                }
            }
        }
    }
}

/* For the graphics test (gpu.c), which holds the line for itself while it runs. */
extern volatile uint32_t j3_gpu_line;
void j3_status_line(const char *s) { fb_status(s); }

static void status_hex(char *b, uint32_t *p, uint32_t v, int digits)
{
    static const char hx[] = "0123456789abcdef";
    for (int i = (digits - 1) * 4; i >= 0; i -= 4)
        b[(*p)++] = hx[(v >> i) & 15u];
}
static void status_dec(char *b, uint32_t *p, uint32_t v)
{
    char t[10];
    int n = 0;
    if (!v) {
        b[(*p)++] = '0';
        return;
    }
    while (v && n < 10) {
        t[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n && *p < 37u)
        b[(*p)++] = t[--n];
}

extern volatile uint64_t exy_deadline[4];
extern uintptr_t gpt0;
volatile uint32_t j3_timer_lost[4];     /* wake-ups found late: core 0, core 1; longest delay of each, 1/32768 s */

/* Run 167: sleeps and delayed calls of 1 to 2 ms came 4 to 24 ms late, though the timer chips are on time.  Every FIQ
 * makes a core go through its timer list, so ask both cores often, and count what is wrong (only read here):
 * [0] core 0, [1] core 1: chip set later than the core's next deadline; [2], [3] that deadline has passed;
 * [4] core 0: first entry of the list earlier than the core's next deadline. */
#define CPU_DATA_ENTRIES (*(uint32_t **)0x803e60b0u)   /* as in smp.c: {pa, va, 0, 0} per core */
volatile uint32_t j3_tq[5];
static uint64_t rd64(const uint8_t *p) { return *(volatile uint32_t *)p | (uint64_t)*(volatile uint32_t *)(p + 4) << 32; }
static void timer_check(void)
{
    uint32_t *e = CPU_DATA_ENTRIES, now = ~*(volatile uint32_t *)(gpt0 + 0x30u);
    for (uint32_t i = 0; e && i < 2u && i < exy_ncpus; i++) {
        const uint8_t *cd = (const uint8_t *)(uintptr_t)e[i * 4u + 1u];
        if (!cd || (i && exy_smp_status[0] != 4u) || (cd[0x114] & 2u))
            continue;
        uint64_t next = rd64(cd + 0x10c), pop = rd64(cd + 0xe0);
        if (!next || next == ~0ull)
            continue;
        if (pop > next + 3u)
            j3_tq[i]++;
        if (!(uint32_t)(next >> 32) && (int32_t)(now - (uint32_t)next) > 3)
            j3_tq[2u + i]++;
        if (!i) {
            uint32_t first = *(volatile uint32_t *)(cd + 0xe8);
            if (first >= 0x80000000u && first < 0x9eb00000u && !(first & 3u) && first != (uint32_t)(uintptr_t)cd + 0xe8u &&
                rd64((const uint8_t *)(uintptr_t)first + 0x18) + 3u < next)
                j3_tq[4]++;
        }
    }
}

/* What the two cores do, looked at every 2 ms from core 0's FIQ (core 1: its last FIQ, at most 2 ms ago), for j3probe:
 * looks, core 0 in programs, core 0 idle, core 1 in programs, core 1 idle, places written; then the places: every 8 ms
 * the address each core was at, 0 = idle.  iOS leaves this part of the commpage empty. */
#define CPU_SHARE_OFF 0xbc0u
#define CPU_PLACES    48u               /* up to 0xca0, where the Wi-Fi counters begin (wifi.c) */
static void cpu_look(void)
{
    volatile uint32_t *w = (volatile uint32_t *)*(uint8_t *volatile *)0x80457114u;
    static uint32_t ok;
    uint32_t i;
    if (!w || exy_smp_status[0] != 4u)
        return;
    w += CPU_SHARE_OFF / 4u;
    if (!ok) {
        for (i = 0; i < 8u + CPU_PLACES; i++)
            if (w[i])
                return;                 /* in use after all */
        ok = 1;
    }
    w[1]++;
    for (i = 0; i < 2u; i++) {
        uint32_t pc = i ? exy_core1_sample[0] : exy_fiq_sample[0], sp = i ? exy_core1_sample[1] : exy_fiq_sample[3];
        uint32_t idle = pc >= 0x800c8350u && pc < 0x800c8368u;  /* machine_idle, after cpsie if */
        if ((sp & 0x1fu) == 0x10u)
            w[2u + 2u * i]++;
        if (idle)
            w[3u + 2u * i]++;
        if (!(w[1] & 3u)) {
            w[8u + w[6] % CPU_PLACES] = idle ? 0 : pc;
            w[6]++;
        }
    }
    w[0] = 0x4a334355u;                 /* J3CU */
}

/* Called from the FIQ handler (fiq.S) with a private stack. */
void exy_debug_poll(void)
{
    if (!exy_dbg_watch)
        return;
    /* Count XNU's own timer0 FIQ (ID60) as well as the debug SYSCNT FIQ
     * (ID63); this tells us whether timer IRQ activity continues after a
     * userspace stall. */
    if (exy_fiq_id != 63u)
        return;
    /* Use the independent AP system timer (SYSCNT, 1 kHz, GIC ID 63)
     * so debug sampling never disturbs XNU's GPTIMER0 timer0 decrementer. */
    volatile uint32_t *sc = (volatile uint32_t *)syscnt;
    uint32_t now_t = ticks_now();
    uint32_t entry_sc = sc[3];
    uint32_t step = (exy_ncpus == 1u && now_t >= FIQ_HIGH_START && now_t < FIQ_HIGH_END) ? 1u : 250u;

    /* Every 25 ms: has a core's wake-up time passed without its timer interrupt?  This interrupt then
     * serves core 0, and SGI 15 makes core 1 look.  The rest below runs every 250 ms as before. */
    if (step == 250u) {
        static uint32_t part, fine;
        static uint32_t counted[2];
        if (exy_display_active && exy_ncpus > 1u) {
            timer_check();
            cpu_look();
            if (exy_smp_status[0] == 4u)
                *(volatile uint32_t *)(gicd + 0xf00u) = (2u << 16) | 15u;
            /* Only every 25 ms, as before Run 167 (screen off since Run 222, always once idle cores rest since Run 226).  Every 2 ms
             * was 500 wake-ups a second for each core, to serve timers that idle cores had thrown away (decr.h). */
            if (!j3_dark && !exy_rest && ++fine < 12u) {
                sc[0] = sc[3] + 2u;
                sc[2] = 1u;
                return;
            }
            fine = 0;
        }
        uint32_t t = ~*(volatile uint32_t *)(gpt0 + 0x30u);
        for (uint32_t i = 0; i < 2u && i < exy_ncpus; i++) {
            uint32_t d = (uint32_t)exy_deadline[i];
            int32_t late = (int32_t)(t - d);
            if (!d || late <= 3 || (i && exy_smp_status[0] != 4u))
                continue;
            if (counted[i] != d) {
                counted[i] = d;
                j3_timer_lost[i]++;
            }
            if ((uint32_t)late > j3_timer_lost[2u + i])
                j3_timer_lost[2u + i] = (uint32_t)late;
            if (i)
                *(volatile uint32_t *)(gicd + 0xf00u) = (2u << 16) | 15u;
        }
        step = exy_display_active && exy_ncpus > 1u && !j3_dark && !exy_rest ? 2u : 25u;
        if (++part < 10u) {
            sc[0] = sc[3] + step;
            sc[2] = 1u;
            return;
        }
        part = 0;
    }

    /* Run 112: record PC/CPSR/thread/interrupt state and periodically
     * persist it to raw eMMC from the debug FIQ itself. */
    fiq_record_sample();
    /* Run 120 controlled test: periodic FIQ raw-eMMC persistence disabled. */
    /* fiq_maybe_persist(); */
    /* Re-arm after persistence work so a slow eMMC write cannot queue a
     * backlog of 1 ms FIQs. */
    sc[0] = sc[3] + step;   /* SYSCNT_ALARM = SHADOW_CNT + step ms */
    sc[2] = 1u;             /* SYSCNT_CTL enable */
    {
        volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
        if (meta[0] == FIQ_RING_MAGIC) {
            uint32_t exit_sc = sc[3];
            uint32_t dur = (uint32_t)(exit_sc - entry_sc);
            if (dur > meta[39])
                meta[39] = dur;
            if (dur > 5u)
                meta[44]++;
            if (dur > 50u)
                meta[45]++;
            meta[38] = exit_sc;  /* end of this FIQ handler */
            meta[37] = step;     /* expected interval to next entry */
        }
    }

    /* Keep doing this once the UI owns the screen: the FIQ also makes core 1 check its timers, so a
     * lost timer interrupt costs at most 250 ms.  Run 151 stopped where this used to stop. */
    if (exy_ncpus > 1u && exy_smp_status[0] == 4u)
        *(volatile uint32_t *)(gicd + 0xf00u) = (2u << 16) | 15u;       /* GICD_SGIR, group 0 */

    /* Two cores: "lr0 lr1 spsr1 step count1 timer1".  spsr1 is its low byte; count1 is every FIQ on
     * core 1, timer1 only those from its own timer.  Step 4: core 1 reached our entry code (smp.c).
     * Over the UI only when the picture has not changed for 20 s. */
    static uint32_t swaps_seen, still;
    still = disp_swaps == swaps_seen ? still + 1u : 0u;
    swaps_seen = disp_swaps;
    if (exy_ncpus > 1u) {
        char b[40];
        uint32_t p = 0;
        status_hex(b, &p, exy_fiq_sample[0], 8);
        b[p++] = ' ';
        status_hex(b, &p, exy_core1_sample[0], 8);
        b[p++] = ' ';
        status_hex(b, &p, exy_core1_sample[1], 2);
        b[p++] = ' ';
        status_dec(b, &p, exy_smp_status[0]);
        b[p++] = ' ';
        status_dec(b, &p, exy_fiq_sample[5]);
        b[p++] = ' ';
        status_dec(b, &p, exy_apt_ticks);
        b[p] = 0;
        if (!j3_gpu_line && (!exy_display_active || still >= 80u))
            fb_status(b);
    } else if (!exy_display_active) {
        char b[40];
        uint32_t p = 0;
        b[p++] = 'P'; b[p++] = '=';
        status_hex(b, &p, exy_fiq_sample[0], 8);
        b[p++] = ' '; b[p++] = 'n'; b[p++] = '=';
        status_dec(b, &p, exy_fiq_sample[1]);
        b[p++] = ' '; b[p++] = 'i'; b[p++] = '=';
        status_dec(b, &p, exy_fiq_id);
        b[p++] = ' '; b[p++] = 'c'; b[p++] = '=';
        status_hex(b, &p, exy_fiq_sample[3], 8);
        b[p] = 0;
        fb_status(b);
    }
}

extern void exy_mark_char(char c);
static void (*volatile mark_fn)(char);
static void trace_mark(char c)
{
    if (!mark_fn)
        mark_fn = (void (*)(char))((uintptr_t)exy_mark_char | 1u);
    mark_fn(c);
}

/* Wraps hfs_MountHFSPlusVolume call in hfs_mountfs: <j> before, <k> on
 * success / <z> on error after.  Exact 7-arg ABI matches the caller. */
typedef int (*hfs_mountvol_fn_t)(void *, void *, int64_t, uint64_t,
                                 void *, void *, void *);
int exy_trace_mountvol(void *a, void *b, int64_t c, uint64_t d,
                       void *e, void *f, void *g)
{
    trace_mark('j');
    hfs_mountvol_fn_t fn =
        (hfs_mountvol_fn_t)(uintptr_t)0x8025af89u;
    int r = fn(a, b, c, d, e, f, g);
    trace_mark(r == 0 ? 'k' : 'z');
    return r;
}

/* Patched by mkxnu_j3.py at build time. */
uint32_t exy_emmc_lba;               /* SYSTEM first LBA (0: disabled) */
uint32_t exy_var_lba, exy_var_sectors;
uint32_t j3_cid[4];                  /* the chip's own number, for hostid.h; never logged */

/* GPTIMER0 timer1 (32.768 kHz, count-down, inverted -> count-up). */
extern uintptr_t gpt0;
static inline uint32_t rd32(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr32(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static inline uint32_t ticks_now(void) { return ~rd32(gpt0 + 0x30u); }
static inline uint32_t syscnt_ms(void) { return rd32(syscnt + 0x0cu); }

static void delay_ticks(uint32_t t)
{
    uint32_t t0 = ticks_now();
    while ((uint32_t)(ticks_now() - t0) < t)
        ;
}
static void delay_ms(uint32_t ms) { delay_ticks(ms * 33u + 1u); }

/* Console logging via the core shim's exy_putc; go through a function
 * pointer because .drv and the core shim are >16 MiB apart. */
extern void exy_putc(char c);
extern uint32_t exy_diag_buf[128];
extern void (*volatile exy_diag_fill_fn)(void);
extern void (*volatile exy_panic_snap_fn)(void);
extern void (*volatile exy_remap_periph_fn)(void);
static void emmc_snapshot(int force);
static void exy_panic_snapshot(void);
void exy_panic_entry(uint32_t a0, uint32_t lr, uint32_t kind);
extern void (*volatile exy_fb_putc)(char);
extern void fbcon_putc(char c);
static void log_init(void)
{
    if (!emmc_putc)
        emmc_putc = (void (*)(char))((uintptr_t)exy_putc | 1u);
    if (!exy_panic_snap_fn)
        exy_panic_snap_fn = exy_panic_snapshot;
    if (!exy_panic_entry_fn)
        exy_panic_entry_fn = exy_panic_entry;
    if (exy_remap_periph_fn)
        exy_remap_periph_fn();
    sh_map_high();
}
static void puts_(const char *s)
{
    while (*s)
        emmc_putc(*s++);
}
static void puthex_(uint32_t v)
{
    static const char hx[] = "0123456789abcdef";
    puts_("0x");
    for (int i = 28; i >= 0; i -= 4)
        emmc_putc(hx[(v >> i) & 15u]);
}
static void putdec_(uint32_t v)
{
    char b[12];
    int n = 0;
    if (!v) {
        emmc_putc('0');
        return;
    }
    while (v && n < 11) {
        b[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n)
        emmc_putc(b[--n]);
}
static void log_err(const char *what, uint32_t v)
{
    emmc_putc('\n');
    puts_("[j3xnu] ");
    puts_(what);
    puts_(" ");
    puthex_(v);
    emmc_putc('\n');
}

/* Freestanding memset/memcpy (GCC emits calls for local zero-inits). */
void *memset(void *dst, int c, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    while (n--)
        *d++ = (uint8_t)c;
    return dst;
}
void *memcpy(void *dst, const void *src, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--)
        *d++ = *s++;
    return dst;
}

/* ---- copies (DMA window is mapped uncached/strongly ordered) ---- */
static void copy_in(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if ((((uintptr_t)d | (uintptr_t)s | n) & 3u) == 0u) {
        uint32_t *dw = (uint32_t *)d;
        const uint32_t *sw = (const uint32_t *)s;
#ifdef __arm__
        /* 32 bytes at a time: single words from the uncached window took about half of each read (Run 170: 11 MB/s) */
        while (n >= 32u) {
            __asm__ volatile("ldmia %1!, {r3, r4, r5, r6, r8, r9, r10, r12}\n\t"
                             "stmia %0!, {r3, r4, r5, r6, r8, r9, r10, r12}"
                             : "+r"(dw), "+r"(sw) :: "r3", "r4", "r5", "r6", "r8", "r9", "r10", "r12", "memory");
            n -= 32u;
        }
#endif
        for (uint32_t i = 0; i < n / 4u; i++)
            dw[i] = sw[i];
    } else {
        for (uint32_t i = 0; i < n; i++)
            d[i] = s[i];
    }
}
static void copy_out(void *dst, const void *src, uint32_t n)
{
    copy_in(dst, src, n);
}
/* ---- SPRD sdhost-3.0 registers (same as src/drivers/emmc.c) ---- */
#define EMMC_BASE          0x20600000u
#define EMMC_DMA_PA        0x9fe00000u
typedef uintptr_t (*j3_ml_io_map_t)(uintptr_t, uint32_t);
uintptr_t sh_base = EMMC_BASE;
static void sh_map_high(void)
{
    if (sh_base == EMMC_BASE) {
        uintptr_t v = ((j3_ml_io_map_t)0x800c0bf5)(EMMC_BASE, 0x1000u);
        if (v)
            sh_base = v;
    }
}
#define EMMC_BASE_CLK      384000000u
#define EMMC_INIT_CLK      400000u
#define EMMC_FAST_CLK      24000000u
#define EMMC_DMA_MAX_BLOCKS 64u   /* 32 KiB at 0x9fe00000 */

#define SH_SYS_ADDR        0x00u
#define SH_BLK_SIZE        0x04u
#define SH_BLK_CNT16       0x06u
#define SH_ARG             0x08u
#define SH_TR_AND_CMD      0x0cu
#define SH_RESPONSE        0x10u
#define SH_HOST_CTRL       0x28u
#define SH_CLK_CTRL        0x2cu
#define SH_TIMEOUT         0x2eu
#define SH_RST             0x2fu
#define SH_INT_ST          0x30u
#define SH_INT_ST_EN       0x34u
#define SH_INT_SIG_EN      0x38u
#define SH_HOST_CTRL_2     0x3eu
#define SH_DELAY_WRITE     0x80u
#define SH_DELAY_READ_POS  0x84u
#define SH_DELAY_READ_NEG  0x88u

#define INT_CMD_END        0x00000001u
#define INT_TRAN_END       0x00000002u
#define INT_DMA_END        0x00000008u
#define INT_ERR            0x00008000u
#define INT_ERR_CMD_TIMEOUT 0x00010000u
#define INT_ERR_CMD_CRC    0x00020000u
#define INT_ERR_CMD_END    0x00040000u
#define INT_ERR_CMD_INDEX  0x00080000u
#define INT_ERR_DATA_TIMEOUT 0x00100000u
#define INT_ERR_DATA_CRC   0x00200000u
#define INT_ERR_DATA_END   0x00400000u
#define INT_ERR_CUR_LIMIT  0x00800000u
#define INT_ERR_ACMD       0x01000000u
#define INT_ERR_ADMA       0x02000000u
#define INT_ERR_ANY (INT_ERR | INT_ERR_CMD_TIMEOUT | INT_ERR_CMD_CRC | \
    INT_ERR_CMD_END | INT_ERR_CMD_INDEX | INT_ERR_DATA_TIMEOUT | \
    INT_ERR_DATA_CRC | INT_ERR_DATA_END | INT_ERR_CUR_LIMIT | \
    INT_ERR_ACMD | INT_ERR_ADMA)

#define RSP_NONE     0x00u
#define RSP_136      0x09u
#define RSP_48       0x1au
#define RSP_48_BUSY  0x1bu
#define RSP_R3       0x02u
#define R1_ERR_MASK  0xfdff8080u

#define EMMC_DLY_WRITE 0x34u
#define EMMC_DLY_RPOS  0x08u
#define EMMC_DLY_RNEG  0x08u

static inline uint32_t sh_rd32(uint32_t off) { return rd32(sh_base + off); }
static inline void sh_wr32(uint32_t off, uint32_t v) { wr32(sh_base + off, v); }
static inline uint16_t sh_rd16(uint32_t off) { return *(volatile uint16_t *)(sh_base + off); }
static inline void sh_wr16(uint32_t off, uint16_t v) { *(volatile uint16_t *)(sh_base + off) = v; }
static inline uint8_t sh_rd8(uint32_t off) { return *(volatile uint8_t *)(sh_base + off); }
static inline void sh_wr8(uint32_t off, uint8_t v) { *(volatile uint8_t *)(sh_base + off) = v; }

static uint8_t data_timeout_val;
static uint32_t card_rca;
static uint32_t card_sectors;
static int card_ready;
static uint32_t emmc_init_err;

static void sdhost_disable_all_int(void)
{
    sh_wr32(SH_INT_SIG_EN, 0);
    sh_wr32(SH_INT_ST_EN, 0);
    sh_wr32(SH_INT_ST, 0xffffffffu);
}

static void sdhost_reset(uint8_t mask)
{
    sh_wr8(SH_RST, (uint8_t)(0x08u | mask));
    for (uint32_t i = 0; i < 1000000u; i++) {
        if (!(sh_rd8(SH_RST) & mask))
            break;
    }
}

static uint32_t sdhost_calc_div(uint32_t base_clk, uint32_t clk)
{
    uint32_t n;
    if (base_clk <= clk)
        return 0;
    n = base_clk / clk;
    n >>= 1;
    if (n)
        n--;
    if ((base_clk / ((n + 1u) << 1)) > clk)
        n++;
    if (n > 2046u)
        n = 2046u;
    return n;
}

static uint8_t sdhost_calc_timeout(uint32_t clock, uint8_t tval)
{
    uint32_t target = tval * clock;
    uint32_t cur = 1u << 16;
    int count = 0;
    while (target > cur) {
        count++;
        cur <<= 1;
    }
    count--;
    if (count < 0 || count >= 0x0f)
        count = 0x0e;
    return (uint8_t)count;
}

static void sdhost_set_clock(uint32_t hz)
{
    if (hz == 0) {
        sh_wr16(SH_CLK_CTRL, 0);
        return;
    }
    uint32_t div = sdhost_calc_div(EMMC_BASE_CLK, hz);
    sh_wr16(SH_CLK_CTRL, 0);
    uint16_t ctrl = (uint16_t)(((div & 0x300u) >> 2) |
                               ((div & 0xffu) << 8) | 0x1u);
    sh_wr16(SH_CLK_CTRL, ctrl);
    for (uint32_t i = 0; i < 1000000u; i++) {
        if (sh_rd16(SH_CLK_CTRL) & 0x2u)
            break;
    }
    uint16_t v = sh_rd16(SH_CLK_CTRL);
    sh_wr16(SH_CLK_CTRL, (uint16_t)(v | 0x4u));
    data_timeout_val = sdhost_calc_timeout(hz, 3);
}

static int sdhost_host_init(void)
{
    /* clk_emmc = <&clk_384m> (parent index 3), gate AHB_EB bit 11. */
    sh_wr32(SH_INT_SIG_EN, 0);
    sh_wr32(SH_INT_ST_EN, 0);
    sh_wr32(SH_INT_ST, 0xffffffffu);

    wr32(0x20e00000u, rd32(0x20e00000u) | (1u << 11));
    wr32(0x21500048u, (rd32(0x21500048u) & ~3u) | 3u);
    __asm__ volatile("dsb sy" ::: "memory");

    sdhost_disable_all_int();
    sdhost_reset(0x01);   /* _RST_ALL */
    sh_wr32(SH_DELAY_WRITE, EMMC_DLY_WRITE);
    sh_wr32(SH_DELAY_READ_POS, EMMC_DLY_RPOS);
    sh_wr32(SH_DELAY_READ_NEG, EMMC_DLY_RNEG);

    /* 1-bit bus, SDMA, SDR12 legacy timing; emmc_try_8bit() widens the bus later. */
    sh_wr8(SH_HOST_CTRL, 0x00);
    sh_wr16(SH_HOST_CTRL_2, 0x0000);
    sdhost_set_clock(EMMC_INIT_CLK);
    return 0;
}

static void sdhost_read_response(uint16_t rsp_type, uint32_t *resp)
{
    uint32_t kind = rsp_type & 0x3u;
    if (kind == 0)
        return;
    if (kind == 1) {
        for (uint32_t i = 0; i < 4u; i++) {
            uint32_t addr = SH_RESPONSE + (3u - i) * 4u;
            resp[i] = sh_rd32(addr) << 8;
            if (i != 3u)
                resp[i] |= sh_rd8(addr - 1u);
        }
    } else {
        resp[0] = sh_rd32(SH_RESPONSE);
    }
}

static int sdhost_cmd(uint8_t index, uint32_t arg, uint16_t rsp_type,
                      uint32_t wait_normal, uint32_t *resp,
                      uint32_t *err_status)
{
    sdhost_disable_all_int();
    sh_wr8(SH_TIMEOUT, data_timeout_val);
    sh_wr32(SH_INT_ST, 0xffffffffu);

    uint32_t filter = wait_normal | INT_ERR_ANY;
    sh_wr32(SH_INT_ST_EN, filter);
    sh_wr32(SH_INT_SIG_EN, filter);

    sh_wr32(SH_ARG, arg);
    uint32_t cmd_field = ((uint32_t)index << 8) | rsp_type;
    __asm__ volatile("dsb sy" ::: "memory");
    sh_wr32(SH_TR_AND_CMD, (cmd_field << 16) | 0u);

    uint32_t got = 0;
    uint32_t t0 = ticks_now();
    for (;;) {
        uint32_t st = sh_rd32(SH_INT_ST);
        if (st) {
            sh_wr32(SH_INT_ST, st);
            if (st & INT_ERR_ANY) {
                if (err_status)
                    *err_status = st;
                sdhost_reset(0x02u | 0x04u);
                sdhost_disable_all_int();
                return -1;
            }
            if (st & INT_CMD_END) {
                sdhost_read_response(rsp_type, resp);
                got |= INT_CMD_END;
            }
            if (st & INT_DMA_END)
                got |= INT_DMA_END;
            if (st & INT_TRAN_END)
                got |= INT_TRAN_END;
            if ((got & wait_normal) == wait_normal)
                break;
        }
        if ((uint32_t)(ticks_now() - t0) > 32768u) { /* 1 s */
            if (err_status)
                *err_status = 0xffffffffu;
            sdhost_reset(0x02u | 0x04u);
            sdhost_disable_all_int();
            return -2;
        }
    }
    sdhost_disable_all_int();
    return 0;
}

/* Data transfer: blocks 1..64 into/from the uncached SDMA window.
 * index is the eMMC command: 8 (EXT_CSD), 17/18 (read), 24/25 (write). */
static int sdhost_xfer(int write, uint8_t index, uint32_t lba, uint32_t blocks,
                       void *mem, uint32_t *err_status)
{
    if (blocks == 0 || blocks > EMMC_DMA_MAX_BLOCKS)
        return -4;
    int multi = (blocks > 1);
    uint32_t bytes = blocks * 512u;

    if (write) {
        copy_in((void *)(uintptr_t)EMMC_DMA_PA, mem, bytes);
        __asm__ volatile("dsb sy" ::: "memory");
    }

    sdhost_disable_all_int();
    sh_wr8(SH_TIMEOUT, data_timeout_val);
    sh_wr16(SH_BLK_SIZE, (uint16_t)(512u | 0x7000u));
    sh_wr16(SH_BLK_CNT16, (uint16_t)blocks);
    sh_wr32(SH_SYS_ADDR, EMMC_DMA_PA);

    uint32_t filter = INT_CMD_END | INT_TRAN_END | INT_DMA_END | INT_ERR_ANY;
    sh_wr32(SH_INT_ST, 0xffffffffu);
    sh_wr32(SH_INT_ST_EN, filter);
    sh_wr32(SH_INT_SIG_EN, filter);

    uint32_t arg = lba;
    uint32_t cmd_field = ((uint32_t)index << 8) | (1u << 5) | RSP_48;
    uint32_t trans = (uint32_t)((multi ? 1u : 0u) << 5) |
                     (write ? 0u : (1u << 4)) |
                     (multi ? (1u << 1) : 0u) | 1u;
    sh_wr32(SH_ARG, arg);
    __asm__ volatile("dsb sy" ::: "memory");
    sh_wr32(SH_TR_AND_CMD, (cmd_field << 16) | trans);

    uint32_t got = 0, rsp = 0, st = 0;
    uint32_t t0 = ticks_now();
    for (;;) {
        st = sh_rd32(SH_INT_ST);
        if (st) {
            sh_wr32(SH_INT_ST, st);
            if (st & INT_ERR_ANY) {
                if (err_status)
                    *err_status = st;
                sdhost_reset(0x02u | 0x04u);
                sdhost_disable_all_int();
                return -1;
            }
            if (st & INT_CMD_END) {
                sdhost_read_response(RSP_48, &rsp);
                got |= INT_CMD_END;
            }
            if (st & INT_DMA_END) {
                sh_wr32(SH_SYS_ADDR, sh_rd32(SH_SYS_ADDR));
                got |= INT_DMA_END;
            }
            if (st & INT_TRAN_END)
                got |= INT_TRAN_END;
            if ((got & (INT_CMD_END | INT_TRAN_END)) ==
                (INT_CMD_END | INT_TRAN_END))
                break;
        }
        if ((uint32_t)(ticks_now() - t0) > 65536u) { /* 2 s */
            if (err_status)
                *err_status = 0xfffffffeu;
            sdhost_reset(0x02u | 0x04u);
            sdhost_disable_all_int();
            return -2;
        }
    }
    sdhost_disable_all_int();

    if (rsp & R1_ERR_MASK) {
        if (err_status)
            *err_status = rsp;
        return -3;
    }

    if (multi) {
        uint32_t stop_rsp = 0, stop_err = 0;
        if (sdhost_cmd(12, 0, RSP_48_BUSY,
                       INT_CMD_END | INT_TRAN_END, &stop_rsp,
                       &stop_err) != 0) {
            if (err_status)
                *err_status = stop_err;
            return -5;
        }
    }

    if (write) {
        /* Wait for card programming to finish (R1 ready-for-data + transfer). */
        int fails = 0;
        for (int i = 0; i < 100; i++) {
            uint32_t sr = 0;
            int rc = sdhost_cmd(13, card_rca << 16, RSP_48, INT_CMD_END,
                                &sr, 0);
            if (rc == 0) {
                fails = 0;
                if ((sr & 0x00000100u) && ((sr & 0x00001e00u) == 0x800u))
                    return 0;
            } else if (++fails >= 3) {
                if (err_status)
                    *err_status = 0xffff0000u | (uint32_t)(-rc);
                return -6;
            }
            delay_ms(1);
        }
        if (err_status)
            *err_status = 0xfffffffc;
        return -6;
    }

    __asm__ volatile("dmb sy" ::: "memory");
    copy_out(mem, (const void *)(uintptr_t)EMMC_DMA_PA, bytes);
    return 0;
}

static int sdhost_read_data(uint8_t index, uint32_t arg, uint8_t *dst,
                            uint32_t *err_status)
{
    return sdhost_xfer(0, index, arg, 1, dst, err_status);
}

static void unstuff_cid(uint32_t *cid, char *name)
{
    for (int i = 0; i < 6; i++) {
        int start = 96 - i * 8;
        int off = 3 - (start / 32);
        int shft = start & 31;
        uint32_t v = cid[off] >> shft;
        if (shft > 24)
            v |= cid[off - 1] << (32 - shft);
        name[i] = (char)(v & 0xffu);
    }
    name[6] = '\0';
}

static uint8_t emmc_ext_csd[512] __attribute__((aligned(8)));

/* Data lines in use, and counters for tools/iosbin/j3probe.c (exy_emmc_publish). */
static uint32_t bus_width = 1;
static uint32_t io_read_blocks, io_write_blocks, io_busy_ticks, io_retries;

/* CMD6 sets one EXT_CSD byte.  183 = bus width (0: 1 line, 2: 8 lines). */
static int emmc_switch(uint32_t index, uint32_t value)
{
    uint32_t rsp = 0, sr = 0, err = 0;
    if (sdhost_cmd(6, (3u << 24) | (index << 16) | (value << 8), RSP_48_BUSY,
                   INT_CMD_END | INT_TRAN_END, &rsp, &err) != 0)
        return -1;
    if (sdhost_cmd(13, card_rca << 16, RSP_48, INT_CMD_END, &sr, &err) != 0)
        return -2;
    return (sr & 0x80u) ? -3 : 0;       /* SWITCH_ERROR */
}

static int emmc_set_width(uint32_t lines)
{
    int rc = emmc_switch(183, lines == 8u ? 2u : 0u);
    if (rc)
        return rc;
    sh_wr8(SH_HOST_CTRL, lines == 8u ? 0x20u : 0x00u);
    bus_width = lines;
    delay_ms(1);
    return 0;
}

/* The board wires all eight lines (Samsung DTS caps).  Same 24 MHz clock and timing as before, so
 * only the number of lines changes.  Every block carries a CRC per line that the controller
 * checks; on top of that, compare known data read both ways before trusting the wide bus. */
static void emmc_try_8bit(void)
{
    static uint8_t one[512] __attribute__((aligned(8))), wide[512] __attribute__((aligned(8)));
    uint32_t err = 0;
    int ok;
    if (sdhost_read_data(17, 1, one, &err) != 0)    /* GPT header */
        return;
    ok = emmc_set_width(8) == 0;
    for (int n = 0; ok && n < 16; n++) {
        ok = sdhost_read_data(17, 1, wide, &err) == 0;
        for (uint32_t i = 0; ok && i < 512u; i++)
            ok = wide[i] == one[i];
    }
    if (!ok) {
        /* the card may already be wide while the host is not, or the reverse */
        sh_wr8(SH_HOST_CTRL, 0x00);
        emmc_set_width(1);
        bus_width = 1;
    }
    puts_("[j3xnu] eMMC data lines: ");
    putdec_(bus_width);
    emmc_putc('\n');
}

/* One transfer; after an error on the wide bus try again, and go back to one line if it persists. */
static int emmc_xfer_retry(int write, uint8_t index, uint32_t lba, uint32_t n, void *mem, uint32_t *err)
{
    uint32_t t0 = ticks_now();
    int rc = sdhost_xfer(write, index, lba, n, mem, err);
    for (int i = 0; rc != 0 && i < 4; i++) {
        uint32_t rsp = 0, e2 = 0;
        io_retries++;
        log_err("eMMC retry, status ", *err);
        sdhost_cmd(12, 0, RSP_48_BUSY, INT_CMD_END | INT_TRAN_END, &rsp, &e2); /* leave data state */
        /* If the card was not in the data state, CMD12 was illegal, and the card says so in its next
         * response.  Read that here so it is not taken for a failure of the retry. */
        sdhost_cmd(13, card_rca << 16, RSP_48, INT_CMD_END, &rsp, &e2);
        delay_ms(2);
        if (i == 1 && bus_width == 8u) {
            sh_wr8(SH_HOST_CTRL, 0x00);
            emmc_set_width(1);
        }
        *err = 0;
        rc = sdhost_xfer(write, index, lba, n, mem, err);
    }
    io_busy_ticks += ticks_now() - t0;
    if (write)
        io_write_blocks += n;
    else
        io_read_blocks += n;
    return rc;
}

/* Commpage + 0xfb0: KiB read, KiB written, ms spent in transfers, lines | retries << 8. */
void exy_emmc_publish(volatile uint32_t *w)
{
    w[0] = io_read_blocks / 2u;
    w[1] = io_write_blocks / 2u;
    w[2] = io_busy_ticks / 4096u * 125u + io_busy_ticks % 4096u * 125u / 4096u;
    w[3] = bus_width | io_retries << 8;
}

static int emmc_init_card(void)
{
    uint32_t rsp[4];
    uint32_t err = 0;

    card_ready = 0;
    emmc_init_err = 0;
    sdhost_host_init();
    delay_ms(2);

    /* CMD0: GO_IDLE_STATE */
    if (sdhost_cmd(0, 0, RSP_NONE, INT_CMD_END, rsp, &err) != 0) {
        emmc_init_err = err ? err : 0x100u;
        return -1;
    }
    delay_ms(2);

    /* CMD1: SEND_OP_COND until OCR ready. */
    int ready = 0;
    uint32_t ocr = 0;
    for (int i = 0; i < 200; i++) {
        err = 0;
        if (sdhost_cmd(1, 0x40ff8080u, RSP_R3, INT_CMD_END, rsp, &err) == 0) {
            ocr = rsp[0];
            if (ocr & 0x80000000u) {
                ready = 1;
                break;
            }
        }
        delay_ms(2);
    }
    if (!ready) {
        emmc_init_err = ocr ? ocr : 0x101u;
        return -2;
    }

    /* CMD2: ALL_SEND_CID */
    uint32_t cid[4] = {0, 0, 0, 0};
    if (sdhost_cmd(2, 0, RSP_136, INT_CMD_END, cid, &err) != 0) {
        emmc_init_err = err ? err : 0x102u;
        return -3;
    }
    for (int i = 0; i < 4; i++)
        j3_cid[i] = cid[i];
    char pnm[8];
    unstuff_cid(cid, pnm);
    puts_("\n[j3xnu] eMMC CID '");
    puts_(pnm);
    puts_("'\n");

    /* CMD3: SEND_RELATIVE_ADDR */
    if (sdhost_cmd(3, 0, RSP_48, INT_CMD_END, rsp, &err) != 0) {
        emmc_init_err = err ? err : 0x103u;
        return -4;
    }
    card_rca = (rsp[0] >> 16) & 0xffffu;

    /* CMD9: SEND_CSD */
    uint32_t csd[4] = {0, 0, 0, 0};
    sdhost_cmd(9, card_rca << 16, RSP_136, INT_CMD_END, csd, &err);

    /* CMD7: SELECT_CARD */
    if (sdhost_cmd(7, card_rca << 16, RSP_48_BUSY,
                   INT_CMD_END | INT_TRAN_END, rsp, &err) != 0) {
        emmc_init_err = err ? err : 0x105u;
        return -5;
    }

    /* CMD16: SET_BLOCKLEN 512 */
    sdhost_cmd(16, 512, RSP_48, INT_CMD_END, rsp, &err);

    /* Move from 400 kHz identification to 24 MHz SDR12. */
    sdhost_set_clock(EMMC_FAST_CLK);
    delay_ms(2);

    /* CMD8: SEND_EXT_CSD; validates the SDMA read path too. */
    err = 0;
    int rc = sdhost_read_data(8, 0, emmc_ext_csd, &err);
    if (rc != 0) {
        sdhost_set_clock(EMMC_INIT_CLK);
        delay_ms(2);
        err = 0;
        rc = sdhost_read_data(8, 0, emmc_ext_csd, &err);
    }
    if (rc != 0) {
        emmc_init_err = err ? err : 0x106u;
        return -6;
    }
    card_sectors = (uint32_t)emmc_ext_csd[212] |
                   ((uint32_t)emmc_ext_csd[213] << 8) |
                   ((uint32_t)emmc_ext_csd[214] << 16) |
                   ((uint32_t)emmc_ext_csd[215] << 24);

    emmc_try_8bit();
    card_ready = 1;
    return 0;
}

static int emmc_read_blocks(uint32_t lba, uint32_t count, void *dst)
{
    if (!card_ready)
        return -1;
    uint8_t *p = (uint8_t *)dst;
    while (count) {
        uint32_t n = count > EMMC_DMA_MAX_BLOCKS ? EMMC_DMA_MAX_BLOCKS : count;
        uint32_t err = 0;
        int rc = emmc_xfer_retry(0, (uint8_t)(n > 1 ? 18 : 17), lba, n, p, &err);
        if (rc != 0) {
            log_err("eMMC read fail err=", err ? err : (uint32_t)(-rc));
            return rc;
        }
        lba += n;
        p += n * 512u;
        count -= n;
    }
    return 0;
}

static int emmc_write_blocks(uint32_t lba, uint32_t count, const void *src)
{
    if (!card_ready)
        return -1;
    const uint8_t *p = (const uint8_t *)src;
    while (count) {
        uint32_t n = count > EMMC_DMA_MAX_BLOCKS ? EMMC_DMA_MAX_BLOCKS : count;
        uint32_t err = 0;
        /* sdhost_xfer handles single and multi; 32 KiB chunks use CMD25. */
        int rc = emmc_xfer_retry(1, (uint8_t)(n > 1 ? 25 : 24), lba, n, (void *)p, &err);
        if (rc != 0) {
            log_err("eMMC write fail err=", err ? err : (uint32_t)(-rc));
            return rc;
        }
        lba += n;
        p += n * 512u;
        count -= n;
    }
    return 0;
}

/* Console-driven raw-eMMC diagnostic snapshot (Run 61): after each
 * console newline (or every 256 bytes) write a 512-byte diagnostic
 * header + the last 3584 bytes of the J3LG ring to raw userdata at
 * 1 GiB + 1 MiB.  TWRP reads this single 4 KiB block directly. */
#define EMMC_DBG_SCRATCH 0x9ff30000u
static volatile uint32_t emmc_io_busy;
static volatile uint32_t emmc_io_since_ms;
static volatile uint32_t emmc_in_strategy;
static volatile uint32_t emmc_strategy_since_ms;
static volatile uint32_t dbg_last_wpos;
static uint32_t panic_snap_sent;

/* Called from the core-shim wrapper on the unaligned-data-access panic
 * call site, before panic() runs, so header/log capture the fault state. */
static void exy_panic_snapshot(void)
{
    if (panic_snap_sent || !card_ready || !exy_var_lba)
        return;
    panic_snap_sent = 1;
    emmc_snapshot(1);
}
void exy_ml_arm_sleep_hook(void)
{
    exy_panic_entry(0x534c5053u, 0u, 9u); /* "SLPS": ml_arm_sleep called */
    for (;;)
        __asm__ volatile("nop");
}
void exy_debugger_hook(void)
{
    exy_panic_entry(0x44424752u, 0u, 10u); /* "DBGR": Debugger called */
    for (;;)
        __asm__ volatile("nop");
}
void exy_panic_entry(uint32_t a0, uint32_t lr, uint32_t kind)
{
    /* Run 137: show the panic text even if the UI had taken the panel. */
    exy_fb_putc = (void (*)(char))((uintptr_t)fbcon_putc | 1u);
    volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
    if (meta[0] == FIQ_RING_MAGIC) {
        meta[16]++;
        meta[17] = a0;
        meta[18] = lr;
        meta[19] = kind;
        __asm__ volatile("dsb" ::: "memory");
    }
    exy_panic_snapshot();
}
static void emmc_snapshot(int force)
{
    if (!card_ready || !exy_var_lba)
        return;
    if (!force && emmc_io_busy)
        return;
    uint32_t was_io_busy = emmc_io_busy;
    if (force && (emmc_io_busy || emmc_in_strategy)) {
        /* Panic path: abort any stuck low-level transfer so the snapshot
         * can still be written. */
        sdhost_reset(0x02u | 0x04u);
        sdhost_disable_all_int();
    }
    uint32_t wpos = *(volatile uint32_t *)(uintptr_t)0x9ff0000cu;
    dbg_last_wpos = wpos;
    emmc_io_since_ms = syscnt_ms();
    __asm__ volatile("dsb" ::: "memory");
    emmc_io_busy = 1;
    if (exy_diag_fill_fn)
        exy_diag_fill_fn();
    uint8_t *scratch = (uint8_t *)EMMC_DBG_SCRATCH;
    for (uint32_t i = 0; i < 512u; i++)
        scratch[i] = ((const uint8_t *)exy_diag_buf)[i];
    uint32_t ring_size = 0x20000u;
    uint32_t total = wpos;
    if (total > ring_size)
        total = ring_size;
    uint32_t taper = total > 3584u ? 3584u : total;
    uint32_t src = (wpos - taper) & (ring_size - 1u);
    const uint8_t *ring = (const uint8_t *)(uintptr_t)0x9ff00040u;
    for (uint32_t i = 0; i < 3584u; i++)
        scratch[512u + i] = 0;
    for (uint32_t i = 0; i < taper; i++)
        scratch[512u + (3584u - taper) + i] = ring[(src + i) & (ring_size - 1u)];
    uint32_t lba = exy_var_lba + exy_var_sectors + 2048u;
    const uint8_t *p = scratch;
    uint32_t count = 8u;
    while (count) {
        uint32_t cn = count > EMMC_DMA_MAX_BLOCKS ? EMMC_DMA_MAX_BLOCKS : count;
        uint32_t err = 0;
        if (sdhost_xfer(1, (uint8_t)(cn > 1 ? 25 : 24), lba, cn,
                        (void *)p, &err) != 0)
            break;
        lba += cn;
        p += cn * 512u;
        count -= cn;
    }
    if (force) {
        uint32_t dlba = exy_var_lba + exy_var_sectors + 2048u;
        uint32_t derr = 0;
        (void)sdhost_xfer(1, 25u, dlba + 8u,
                          (FIQ_RING_SLOTS * FIQ_RING_WORDS * 4u) / 512u,
                          (void *)(uintptr_t)FIQ_RING_BASE, &derr);
        derr = 0;
        (void)sdhost_xfer(1, 24u, dlba + 36u, 1u,
                          (void *)(uintptr_t)FIQ_SHA_BASE, &derr);
        derr = 0;
        (void)sdhost_xfer(1, 24u, dlba + 37u, 1u,
                          (void *)(uintptr_t)FIQ_GAP_BASE, &derr);
    }
    emmc_io_busy = was_io_busy ? 1u : 0u;
}


/* ---- Run 112 FIQ/timer sampling and FIQ-driven persistent checkpoints ----
 * Written from the 250 ms debug FIQ while it has a private 2 KiB stack, so it
 * cannot rely on any userspace/XNU timer work still running.
 */
static inline uint32_t fiq_rd_cpsr(void)
{
    uint32_t v;
    __asm__ volatile("mrs %0, cpsr" : "=r"(v));
    return v;
}
static inline uint32_t fiq_rd_thread(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 4" : "=r"(v));
    return v;
}

static void __attribute__((unused)) fiq_count_other(uint32_t id)
{
    volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
    if (meta[0] != FIQ_RING_MAGIC)
        return;
    if (id == 60u)
        meta[10]++;
    else
        meta[11]++;
}

static uint32_t fiq_get_interrupted_sp(void)
{
    uint32_t sp;
    __asm__ volatile(
        "mrs r0, spsr\n"
        "and r1, r0, #0x1f\n"
        "cmp r1, #0x10\n"
        "it eq\n"
        "moveq r1, #0x1f\n"
        "mrs r2, cpsr\n"
        "bic r3, r2, #0x1f\n"
        "orr r1, r3, r1\n"
        "msr cpsr_c, r1\n"
        "mov r3, sp\n"
        "msr cpsr_c, r2\n"
        "mov %0, r3\n"
        : "=r"(sp) :: "r0", "r1", "r2", "r3", "cc", "memory");
    return sp;
}

static void fiq_capture_sha(uint32_t now, uint32_t pc, uint32_t lr,
                            uint32_t spsr, uint32_t thread, uint32_t cpu_data)
{
    volatile uint32_t *rec = (volatile uint32_t *)(uintptr_t)FIQ_SHA_BASE;
    volatile uint32_t *regs = (volatile uint32_t *)exy_fiq_regs;
    uint32_t isp = fiq_get_interrupted_sp();
    rec[0] = 0x53484131u; /* "SHA1" */
    rec[1]++;
    rec[2] = now;
    rec[3] = pc;
    rec[4] = lr;
    rec[5] = spsr;
    rec[6] = thread;
    rec[7] = cpu_data;
    rec[8] = isp;
    for (uint32_t i = 0; i < 8u; i++)
        rec[9u + i] = regs[i];
    uint32_t mode = spsr & 0x1fu;
    uint32_t n = 0;
    for (uint32_t i = 0; i < 16u; i++)
        rec[18u + i] = 0;
    for (uint32_t i = 0; i < 32u; i++)
        rec[34u + i] = 0;
    for (uint32_t i = 0; i < 16u; i++)
        rec[66u + i] = 0;
    for (uint32_t i = 0; i < 8u; i++)
        rec[82u + i] = 0;
    if ((mode == 0x13u || mode == 0x12u || mode == 0x17u || mode == 0x1bu) &&
        isp >= 0x80000000u && isp < 0xffff0000u && (isp & 3u) == 0u) {
        volatile uint32_t *stk = (volatile uint32_t *)(uintptr_t)isp;
        for (uint32_t off = 0; off < 128u; off++) {
            uint32_t v = stk[off];
            if (v >= 0x80002000u && v < 0x81125000u && n < 8u) {
                rec[18u + n * 2u] = off * 4u;
                rec[19u + n * 2u] = v;
                n++;
            }
        }
        for (uint32_t i = 0; i < 32u; i++)
            rec[34u + i] = stk[60u + i]; /* SP+240..SP+364 */
    }
    rec[17] = n;
    uint32_t r4 = regs[4];
    if (r4 >= 0x80000000u && r4 < 0xffff0000u && (r4 & 3u) == 0u) {
        volatile uint32_t *st = (volatile uint32_t *)(uintptr_t)r4;
        for (uint32_t i = 0; i < 8u; i++)
            rec[82u + i] = st[i];
    }
    uint32_t r5 = regs[5];
    if (r5 >= 0x80000000u && r5 < 0xffff0000u && (r5 & 3u) == 0u) {
        volatile uint32_t *d = (volatile uint32_t *)(uintptr_t)(r5 - 64u);
        for (uint32_t i = 0; i < 16u; i++)
            rec[66u + i] = d[i];
    }
    __asm__ volatile("dsb" ::: "memory");
    volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
    if (meta[0] == FIQ_RING_MAGIC) {
        meta[29]++;
        meta[28] = 1u;
    }
}

static void fiq_record_sample(void)
{
    volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
    if (meta[0] != FIQ_RING_MAGIC) {
        for (uint32_t i = 0; i < 16u; i++)
            meta[i] = 0;
        meta[0] = FIQ_RING_MAGIC;
    }
    uint32_t total = meta[1];
    uint32_t idx = total & (FIQ_RING_SLOTS - 1u);
    uint32_t now = ticks_now();
    uint32_t lr = exy_fiq_sample[0];
    uint32_t spsr = exy_fiq_sample[3];
    uint32_t pc = lr - ((spsr & 0x20u) ? 2u : 4u);
    uint32_t thread = fiq_rd_thread();
    uint32_t cpu_data = 0;
    if (thread >= 0x80000000u && thread < 0xffff0000u)
        cpu_data = *(volatile uint32_t *)(uintptr_t)(thread + 0x5acu);
    volatile uint32_t *sc = (volatile uint32_t *)(uintptr_t)syscnt;
    uint32_t sc_now = sc[3];

    volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)
        (FIQ_RING_BASE + idx * (FIQ_RING_WORDS * 4u));
    dst[0] = now;
    dst[1] = pc;
    dst[2] = spsr;
    dst[3] = thread;
    dst[4] = cpu_data;
    dst[5] = exy_fiq_id;
    dst[6] = lr;
    dst[7] = exy_fiq_sample[1];
    dst[8] = exy_fiq_dbg[0];
    dst[9] = rd32(gicc + 0x018u);   /* GICC_HPPIR */
    dst[10] = rd32(gicd + 0x104u);  /* GICD_ISENABLER1 */
    dst[11] = rd32(gicd + 0x204u);  /* GICD_ISPENDR1 */
    dst[12] = rd32(gpt0 + 0x08u);   /* TMR_CTL(0) */
    dst[13] = rd32(gpt0 + 0x0cu);   /* TMR_INT(0) */
    dst[14] = sc_now;               /* SYSCNT 1 kHz counter */
    dst[15] = fiq_rd_cpsr();

    uint32_t last_exit = meta[38];
    if (last_exit) {
        uint32_t expected = meta[37] ? meta[37] : 250u;
        uint32_t gap = (uint32_t)(sc_now - last_exit);
        uint32_t over = gap > expected ? gap - expected : 0u;
        if (over > meta[40])
            meta[40] = over;
        if (over > 5u)
            meta[41]++;
        if (over > 50u)
            meta[42]++;
        if (over > 250u)
            meta[43]++;
        if (over > 5u) {
            volatile uint32_t *g = (volatile uint32_t *)(uintptr_t)FIQ_GAP_BASE;
            uint32_t n = meta[47];
            uint32_t idx = n & 7u;
            volatile uint32_t *ev = &g[8u + idx * 13u];
            ev[0] = fiq_prev_timer;
            ev[1] = last_exit;
            ev[2] = sc_now;
            ev[3] = gap;
            ev[4] = over;
            ev[5] = fiq_prev_pc;
            ev[6] = fiq_prev_lr;
            ev[7] = fiq_prev_spsr;
            ev[8] = fiq_prev_thread;
            ev[9] = pc;
            ev[10] = lr;
            ev[11] = spsr;
            ev[12] = thread;
            meta[47] = n + 1u;
            g[1] = n + 1u;
            if (over > g[2])
                g[2] = over;
            if (gap > g[6])
                g[6] = gap;
            g[3] = (n + 1u) & 7u;
            meta[46] = 1u;  /* gap sector dirty */
            __asm__ volatile("dsb" ::: "memory");
        }
    }
    meta[32] = sc_now;

    if (now >= FIQ_WIN_START && now < FIQ_WIN_END) {
        uint32_t slot = (now - FIQ_WIN_START) >> 13; /* 8192 ticks = 250 ms */
        if (slot < FIQ_WIN_SLOTS) {
            volatile uint32_t *wd = (volatile uint32_t *)(uintptr_t)
                (FIQ_WIN_BASE + slot * (FIQ_RING_WORDS * 4u));
            for (uint32_t i = 0; i < FIQ_RING_WORDS; i++)
                wd[i] = dst[i];
            meta[15] = 1u;  /* window dirty */
        }
    }
    meta[2] = (total + 1u) & (FIQ_RING_SLOTS - 1u);
    meta[1] = total + 1u;
    __asm__ volatile("dsb" ::: "memory");
    if (pc >= 0x8050b19cu && pc < 0x8050c104u)
        fiq_capture_sha(now, pc, lr, spsr, thread, cpu_data);
    fiq_prev_pc = pc;
    fiq_prev_lr = lr;
    fiq_prev_spsr = spsr;
    fiq_prev_thread = thread;
    fiq_prev_timer = now;
}

static uint32_t fiq_write_header_sector(uint32_t base)
{
    if (!exy_diag_fill_fn)
        return 0xffffffffu;
    exy_diag_fast = 1u;
    exy_diag_fill_fn();
    exy_diag_fast = 0u;
    uint8_t *scratch = (uint8_t *)(uintptr_t)EMMC_DBG_SCRATCH;
    for (uint32_t i = 0; i < 512u; i++)
        scratch[i] = ((const uint8_t *)exy_diag_buf)[i];
    __asm__ volatile("dsb sy" ::: "memory");
    uint32_t st = 0;
    int rc = sdhost_xfer(1, 24u, base, 1u, scratch, &st);
    if (rc)
        return st ? st : (0x80000000u | (uint32_t)(-rc));
    return 0;
}

static void __attribute__((unused)) fiq_maybe_persist(void)
{
    volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
    if (meta[0] != FIQ_RING_MAGIC)
        return;
    uint32_t now = ticks_now();
    volatile uint32_t *sc = (volatile uint32_t *)(uintptr_t)syscnt;
    uint32_t sc_now = sc[3];
    uint32_t busy_flags = (emmc_in_strategy ? 1u : 0u) |
                          (emmc_io_busy ? 2u : 0u);
    uint32_t dur_strategy = 0, dur_io = 0;
    if (emmc_in_strategy && emmc_strategy_since_ms)
        dur_strategy = (uint32_t)(sc_now - emmc_strategy_since_ms);
    if (emmc_io_busy && emmc_io_since_ms)
        dur_io = (uint32_t)(sc_now - emmc_io_since_ms);
    uint32_t dur = dur_strategy > dur_io ? dur_strategy : dur_io;
    int stuck = 0;
    if (!busy_flags) {
        meta[20] = 0;
    } else {
        meta[20] = dur;
        if (dur > meta[23])
            meta[23] = dur;
        if ((emmc_io_busy && dur_io >= 10000u) ||
            (!emmc_io_busy && emmc_in_strategy && dur_strategy >= 10000u))
            stuck = 1;
    }
    int due_common = (meta[5] == 0u) ||
                     ((uint32_t)(now - meta[5]) >= 32768u);
    int in_win = now >= FIQ_WIN_START && now < FIQ_WIN_END;
    int do_win = 0;
    if (meta[15]) {
        if (in_win && (meta[14] == 0u ||
                       (uint32_t)(now - meta[14]) >= 163840u))
            do_win = 1;
        else if (now >= FIQ_WIN_END)
            do_win = 1;
    }
    int high = now >= FIQ_HIGH_START && now < FIQ_HIGH_END;
    int do_high_hdr = high && (meta[24] == 0u ||
                               (uint32_t)(sc_now - meta[24]) >= 100u);
    int do_high_ring = high && (meta[26] == 0u ||
                                (uint32_t)(sc_now - meta[26]) >= 250u);
    if (!due_common && !do_win && !do_high_hdr && !do_high_ring)
        return;
    if (!card_ready || !exy_var_lba || (busy_flags && !stuck)) {
        meta[6]++;
        return;
    }
    int forced = (busy_flags && stuck);
    uint32_t was_io_busy = emmc_io_busy;
    if (forced && emmc_io_busy && dur_io >= 10000u) {
        /* A single transfer has been continuously busy for >10 s.  Abort
         * the stuck low-level transfer so we can persist diagnostics; a
         * normal HFS transfer completes well under this timeout. */
        sdhost_reset(0x02u | 0x04u);
        sdhost_disable_all_int();
    }
    if (forced) {
        meta[21]++;
        meta[22] = busy_flags;
    }
    emmc_io_busy = 1;
    uint32_t base = exy_var_lba + exy_var_sectors + 2048u;
    uint32_t st = 0;
    if (do_win) {
        meta[12]++;
        int rc = sdhost_xfer(1, 25u, base + 16u,
                             (FIQ_WIN_SLOTS * FIQ_RING_WORDS * 4u) / 512u,
                             (void *)(uintptr_t)FIQ_WIN_BASE, &st);
        if (rc)
            meta[13] = st ? st : (0x80000000u | (uint32_t)(-rc));
        else {
            meta[13] = 0;
            meta[14] = now;
            meta[15] = 0;
        }
    }
    if (meta[28]) {
        meta[30]++;
        st = 0;
        int rc_sha = sdhost_xfer(1, 24u, base + 36u, 1u,
                                 (void *)(uintptr_t)FIQ_SHA_BASE, &st);
        if (rc_sha)
            meta[31] = st ? st : (0x80000000u | (uint32_t)(-rc_sha));
        else {
            meta[31] = 0;
            meta[28] = 0;
        }
    }
    if (meta[46]) {
        volatile uint32_t *g = (volatile uint32_t *)(uintptr_t)FIQ_GAP_BASE;
        g[4]++;
        st = 0;
        int rc_gap = sdhost_xfer(1, 24u, base + 37u, 1u,
                                 (void *)(uintptr_t)FIQ_GAP_BASE, &st);
        if (rc_gap)
            g[5] = st ? st : (0x80000000u | (uint32_t)(-rc_gap));
        else {
            g[5] = 0;
            meta[46] = 0;
        }
    }
    int write_ring = due_common || do_high_ring;
    if (write_ring) {
        if (due_common) {
            meta[3]++;
            meta[5] = now;
        }
        if (do_high_ring) {
            meta[26] = sc_now;
            meta[27]++;
        }
        st = 0;
        int rc = sdhost_xfer(1, 25u, base + 8u,
                             (FIQ_RING_SLOTS * FIQ_RING_WORDS * 4u) / 512u,
                             (void *)(uintptr_t)FIQ_RING_BASE, &st);
        if (rc)
            meta[9] = st ? st : (0x80000000u | (uint32_t)(-rc));
        else
            meta[9] = 0;
    }
    if (due_common || do_win || do_high_hdr || do_high_ring) {
        meta[24] = sc_now;
        meta[25]++;
        meta[8] = fiq_write_header_sector(base);
        meta[4] = (meta[8] || meta[9] || meta[13]) ? 1u : 0u;
        if (!meta[4])
            meta[7] = now;
    }
    emmc_io_busy = was_io_busy;
}

/* ---- md1 block device ---- */
static void md1_add(void)
{
    static volatile uint32_t done;
    volatile uint32_t *md = MDEV(1);

    if (done || !exy_var_lba || (md[3] & 1u))
        return;
    if (__sync_lock_test_and_set(&done, 1u))
        return;
    md[0] = md[1] = 0;
    md[2] = exy_var_sectors >> 3;  /* pages */
    md[4] = 512;
    md[5] = 1 | (uint32_t)MDEV_BMAJOR << 24;
    md[7] = (uint32_t)devfs_make_node(md[5], 1 /* DEVFS_BLOCK */, 0,
                                      5 /* operator */, 0600, md_node_fmt, 1);
    __asm__ volatile("dmb ish" ::: "memory");
    md[3] |= 1;  /* mdInited */
    if (emmc_putc)
        puts_("\n[j3xnu] md1 node added\n");
}

/* ---- serialization with an XNU mutex (IRQ/FIQ stay enabled) ---- */
static volatile uint32_t emmc_lock;
static void *volatile emmc_mtx;

static void spin_lock_(volatile uint32_t *lk)
{
    uint32_t tmp, res;
    /* Rd and Rt must be distinct registers for STREX on Cortex-A7. */
    __asm__ volatile(
        "1: ldrex %0, [%2]\n"
        "   cmp   %0, #0\n"
        "   bne   1b\n"
        "   mov   %0, #1\n"
        "   strex %1, %0, [%2]\n"
        "   cmp   %1, #0\n"
        "   bne   1b\n"
        "   dmb   ish\n"
        : "=&r"(tmp), "=&r"(res) : "r"(lk) : "cc", "memory");
}
static void spin_unlock_(volatile uint32_t *lk)
{
    __asm__ volatile("dmb ish" ::: "memory");
    *lk = 0;
    __asm__ volatile("dsb\nsev" ::: "memory");
}

static void *get_mtx(void)
{
    if (emmc_mtx)
        return emmc_mtx;
    void *l = shim_iolock_alloc();
    void *m = l ? shim_iolock_mach(l) : 0;
    if (!m)
        return 0;
    uint32_t f;
    __asm__ volatile("mrs %0, cpsr\ncpsid if" : "=r"(f) :: "memory");
    spin_lock_(&emmc_lock);
    if (!emmc_mtx)
        emmc_mtx = m;
    spin_unlock_(&emmc_lock);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(f) : "memory");
    return emmc_mtx;
}

/* Replaces mdevbdevsw.d_strategy (0x80404908 -> 0x800d4461). */
void exy_md_strategy(buf_t bp)
{
    emmc_strategy_since_ms = syscnt_ms();
    __asm__ volatile("dsb" ::: "memory");
    emmc_in_strategy = 1;
    log_init();
    uint32_t minor = buf_device(bp) & 0xffffffu;
    static uint32_t md1_entry_seq;
    int show_entry = (minor == 1u && md1_entry_seq < 30u);
    if (show_entry) {
        int64_t bn = buf_blkno(bp);
        puts_("\n[j3xnu] S");
        putdec_(md1_entry_seq++);
        puts_(" min=1 cnt=");
        putdec_(buf_count(bp));
        puts_(" fl=");
        puthex_((uint32_t)buf_flags(bp));
        puts_(" blk=");
        putdec_((uint32_t)bn);
        puts_(" vl=");
        puthex_(exy_var_lba);
    }
    md1_add();  /* first I/O comes after IOFindBSDRoot made md0: devfs is up */

    if (!exy_emmc_lba || minor > 1 || (minor == 1 && !exy_var_lba)) {
        if (show_entry) puts_(" F");
        mdevstrategy(bp);
        emmc_in_strategy = 0;
        return;
    }

    uint32_t count = buf_count(bp), err = 0;
    uint32_t base = minor ? exy_var_lba : exy_emmc_lba;
    int64_t blkno = buf_blkno(bp);
    uint64_t sec_sz = MDEV_SECSIZE(minor);
    uint64_t limit = minor ? (uint64_t)exy_var_sectors << 9
                           : (uint64_t)MDEV(0)[2] << 12;
    uint64_t off = (blkno >= 0) ? ((uint64_t)blkno * sec_sz) : 0ull;
    int write = !(buf_flags(bp) & B_READ);
    void *va = 0;
    int map_err = 0;
    int dbg_show = 0;

    if (write && minor == 0)
        err = 30;  /* EROFS */
    else if (blkno < 0 || !sec_sz || (uint64_t)blkno > limit / sec_sz ||
             ((off | count) & 511u) || off > limit ||
             (uint64_t)count > limit - off)
        err = 22;  /* EINVAL: never touch sectors outside the partition */
    else if (count && (map_err = buf_map(bp, &va)) == 0) {
        uint32_t lba = base + (uint32_t)(off >> 9);
        static uint32_t io_seq, md1_io_seq;
        uint32_t iseq = (minor == 1) ? md1_io_seq++ : io_seq++;
        int dbg = (minor == 1 && iseq < 40u) || (minor == 0 && iseq < 6u);
        dbg_show = dbg;
        if (dbg) {
            puts_("\n[j3xnu] md");
            putdec_(minor);
            puts_(write ? " W " : " R ");
            putdec_(lba);
            puts_("+");
            putdec_(count);
            puts_(" ");
        }
        if (!card_ready) {
            int rc = emmc_init_card();
            if (rc != 0) {
                emmc_putc('\n');
                puts_("[j3xnu] eMMC init failed rc=");
                putdec_((uint32_t)(-rc));
                puts_(" err=");
                puthex_(emmc_init_err);
                emmc_putc('\n');
                err = 5;  /* EIO */
            } else {
                puts_("\n[j3xnu] eMMC ready sectors=");
                putdec_(card_sectors);
                emmc_putc('\n');
            }
        }

        int is_scan_read = (minor == 1u && !write && count >= 32768u);
        if (!err) {
            if (dbg) emmc_putc('L');
            void *mtx = get_mtx();
            if (dbg) emmc_putc(mtx ? 'M' : 'm');
            if (mtx)
                shim_lck_mtx_lock(mtx);
            if (dbg) emmc_putc('K');
            emmc_io_since_ms = syscnt_ms();
            __asm__ volatile("dsb" ::: "memory");
            emmc_io_busy = 1;
            if (write)
                err = emmc_write_blocks(lba, count >> 9, va) ? 5 : 0;
            else
                err = emmc_read_blocks(lba, count >> 9, va) ? 5 : 0;
            emmc_io_busy = 0;
            if (dbg) { emmc_putc('T'); emmc_putc(err ? 'E' : 'O'); }
            if (dbg && !write && !err && count >= 32768u) {
                volatile uint32_t *w = (volatile uint32_t *)va;
                puts_(" d=");
                puthex_(w[0]);
                emmc_putc(',');
                puthex_(w[1]);
                emmc_putc(',');
                puthex_(w[2]);
                emmc_putc(',');
                puthex_(w[3]);
            }
            if (mtx)
                shim_lck_mtx_unlock(mtx);
            if (dbg) emmc_putc('U');
        }
        buf_unmap(bp);
        if (dbg) emmc_putc('B');

        if (err) {
            log_err("md I/O error lba=", lba);
            puts_(" count=");
            putdec_(count);
            puts_(" minor=");
            putdec_(minor);
            puts_(" err=");
            puthex_((uint32_t)err);
            emmc_putc('\n');
        } else if (dbg) {
            emmc_putc('\n');
        }
        if (is_scan_read) {
            exy_dbg_watch = 1;
            /* Arm the independent AP system timer (SYSCNT IRQ ID63) for
             * 250 ms debug FIQ sampling.  Leave timer0 to XNU. */
            volatile uint32_t *sc = (volatile uint32_t *)syscnt;
            volatile uint32_t *gd = (volatile uint32_t *)0x12001000u;
            volatile uint8_t *gdb = (volatile uint8_t *)gd;
            volatile uint32_t *gc = (volatile uint32_t *)0x12002000u;
            sc[2] = 0u;
            sc[2] = 8u;
            sc[0] = sc[3] + 250u;
            sc[2] = 1u;
            gd[0x004u / 4u] = 3u;
            gd[(0x080u + 4u) / 4u] &= ~(1u << 31);  /* IGROUPR1: ID63 group 0 */
            gdb[0x400u + 63u] = 0x00u;              /* priority 0 */
            gdb[0x800u + 63u] = 0x01u;              /* target CPU0 */
            gd[(0x280u + 4u) / 4u] = 1u << 31;      /* ICPENDR1 clear ID63 */
            gd[(0x100u + 4u) / 4u] = (1u << 28) | (1u << 31);
            gc[0x004u / 4u] = 0xf0u;
            gc[0x000u / 4u] = 0x0fu;
            puts_("\n[j3xnu] watch armed isr1=");
            puthex_(gd[(0x100u + 4u) / 4u]);
            puts_(" sys=");
            puthex_(sc[1]);
            emmc_putc(',');
            puthex_(sc[3]);
            puts_(" sc=");
            puthex_(sc[2]);
            {
                uint32_t cpsr;
                __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
                puts_(" cp=");
                puthex_(cpsr);
            }
            emmc_putc('\n');
        }
    } else if (count) {
        err = 5;
        log_err("md buf_map fail ", (uint32_t)map_err);
    }

    if (err)
        buf_seterror(bp, err);
    if (dbg_show) emmc_putc('S');
    buf_setresid(bp, err ? count : 0);
    if (dbg_show) emmc_putc('D');
    buf_biodone(bp);
    if (dbg_show) emmc_putc('E');
    emmc_in_strategy = 0;
    /* Run 120 controlled test: periodic strategy raw-eMMC snapshot disabled
     * (panic/halt snapshot path still works). */
    if (0 && exy_diag_fill_fn && card_ready && !emmc_io_busy) {
        static uint32_t last_snap_ticks;
        uint32_t stn = ticks_now();
        if ((uint32_t)(stn - last_snap_ticks) >= 65536u) {
            last_snap_ticks = stn;
            uint32_t scpsr;
            __asm__ volatile("mrs %0, cpsr\ncpsid i" : "=r"(scpsr) :: "memory");
            emmc_snapshot(0);
            __asm__ volatile("msr cpsr_c, %0" :: "r"(scpsr) : "memory");
        }
    }
}
