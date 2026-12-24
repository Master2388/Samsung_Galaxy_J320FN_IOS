/*
 * Mali-400 MP2 service for iOS programs (J3_GL=1): takes drawing jobs from the OpenGL ES driver in
 * gpu/ios-gl and runs them one after the other on a kernel thread.
 *
 * Adapted from tools/xnushim/gpu.c and gpu/mali400/mali400.c in square3ang/m0xnu (GPL-3.0 and GPL-2.0),
 * changed for two pixel processors, this phone's memory, power and 32.768 kHz timer.  Same command
 * numbers and structures, so the user-space side stays the same.
 *
 * The service appears only after the contact test (gpu.c).  J3_GL=1: three minutes after the display starts,
 * for /usr/libexec/j3gltest; iOS itself draws with the CPU.  J3_GL=2: before iOS starts drawing, for backboardd,
 * the program that puts every picture on the screen together.  All others draw their own part with the CPU.
 */
#include <stdint.h>
#include "nap.h"

#define PPS          2u
/* RAM above the framebuffer and Samsung's overlay area.  XNU never uses it: its memory ends at
 * 0x9eb00000.  0x9fe00000 belongs to the storage driver. */
#define POOL_PA      0xa0000000u
#define POOL_LEN     0x1c000000u         /* 448 MiB */
#define WORK_PA      0xbc000000u         /* page tables */
#define STATUS_PA    0xbc200000u         /* one page: number of the last finished job */
#define RAM_END      0xe0000000u
#define POOL_VA      0x04000000u         /* where the chip sees the pool */
#define PT_NUM       144u
#define WORK_LEN     ((1u + PT_NUM) * 0x1000u)
#define APP_POOL     0x03800000u         /* 56 MiB for each program */
#define CLIENTS      (POOL_LEN / APP_POOL)
#define BB_SLOTS     2u                  /* backboardd: 112 MiB, parts 0 and 1 */
#define PAGE_FLAGS   0x18fu              /* present, readable, writable, cached for reading */
#define PAGE_READ    0x18bu              /* the same without writable */
/* Pictures of apps that the chip reads where iOS keeps them (Run 182): one table for each, read only. */
#define SHARE_VA     0x40000000u
#define SHARE_LEN    0x00400000u         /* 4 MiB: a full-screen picture has 3.5 */
#define SHARES       32u
#define BB_SHARES    24u                 /* the first 24: backboardd, read only; the others: apps, for their finished pictures (Run 184) */
#define APP_KEEP     3u                  /* so many for each app; iOS gives an app two or three in turn */
#define BLANK_PA     0xbc201000u         /* one empty page behind every place that is not in use */
_Static_assert(STATUS_PA + 0x1000u <= RAM_END && WORK_PA + WORK_LEN <= STATUS_PA, "work area");
_Static_assert(POOL_PA + POOL_LEN <= WORK_PA && CLIENTS == 8u, "pool");
_Static_assert((POOL_LEN >> 22) + SHARES <= PT_NUM, "page tables for the whole pool and the shared pictures");
_Static_assert(BLANK_PA + 0x1000u <= RAM_END && SHARE_VA >= POOL_VA + POOL_LEN, "shared pictures");

struct pp_submit { uint32_t num_pp, plbu[4], stack[4], frame[23], wb[36]; };
struct gpp_submit { uint32_t gp[6]; struct pp_submit pp; };

/* ---- checks without hardware, also used by tests/mali_test.c ---- */
/* Is [pa, pa + len) whole pages inside this program's memory? */
/* `want` neighbouring free parts from `first` on: the number of the first one, or -1. Bit n of `taken`: part n is in use. */
int j3_mali_find_parts(uint32_t taken, uint32_t first, uint32_t count, uint32_t want)
{
    uint32_t i, m = (1u << want) - 1u;
    for (i = first; i + want <= count; i++)
        if (!(taken >> i & m))
            return (int)i;
    return -1;
}
int j3_mali_range_ok(uint32_t pa, uint32_t len, uint32_t base, uint32_t size)
{
    return len && !((pa | len) & 0xfffu) && pa >= base && pa - base < size && len <= size - (pa - base);
}

/* Fill page tables for [va, va + len) -> pa.  tab: directory, then PT_NUM tables. */
int j3_mali_map(volatile uint32_t *tab, uint32_t tab_pa, uint32_t *used, uint32_t va, uint32_t pa, uint32_t len)
{
    uint32_t o;
    if ((va | pa | len) & 0xfffu || !len || va + (len - 1u) < va || pa + (len - 1u) < pa)
        return -1;
    for (o = 0; o < len; o += 0x1000u) {
        uint32_t a = va + o, d = tab[a >> 22];
        if (!(d & 1u)) {
            if (*used >= PT_NUM)
                return -1;
            d = (tab_pa + 0x1000u * (1u + (*used)++)) | 1u;
            tab[a >> 22] = d;
        }
        tab[((d & ~0xfffu) - tab_pa) / 4u + (a >> 12 & 0x3ffu)] = (pa + o) | PAGE_FLAGS;
    }
    return 0;
}

/* One page of a shared picture; its table is there already. */
int j3_mali_share_page(volatile uint32_t *tab, uint32_t tab_pa, uint32_t slot, uint32_t off, uint32_t pa, uint32_t flags)
{
    uint32_t d;
    if (slot >= SHARES || off >= SHARE_LEN || (off | pa) & 0xfffu)
        return -1;
    d = tab[(SHARE_VA >> 22) + slot];
    if (!(d & 1u))
        return -1;
    tab[((d & ~0xfffu) - tab_pa) / 4u + (off >> 12)] = pa | flags;
    return 0;
}

/* Tables for all shared pictures, everything blank. */
int j3_mali_share_init(volatile uint32_t *tab, uint32_t tab_pa, uint32_t *used)
{
    uint32_t i, o;
    for (i = 0; i < SHARES; i++) {
        if (j3_mali_map(tab, tab_pa, used, SHARE_VA + i * SHARE_LEN, BLANK_PA, 0x1000u))
            return -1;
        for (o = 0; o < SHARE_LEN; o += 0x1000u)
            j3_mali_share_page(tab, tab_pa, i, o, BLANK_PA, PAGE_READ);
    }
    return 0;
}

/* Does output i stay inside [lo, lo + len), every line of it, up to a whole block of 16?  Only plain colour pictures, line after line:
 * [0] type 2, [2] format 3 (8 bits each of red, green, blue, alpha), [3] no averaging, [4] layout 0, [5] line length in 8 bytes, [7] [8] one sample. */
int j3_mali_out_in(const struct pp_submit *p, uint32_t i, uint32_t lo, uint32_t len)
{
    const uint32_t *w = &p->wb[i * 12u];
    uint32_t lines = p->frame[11] + 1u, width = p->frame[10] + 1u;
    if (w[0] != 2u || w[2] != 3u || w[3] || w[4] || (w[7] & ~1u) || w[8] || (w[1] & 7u) || !lines || lines > 4096u || !width || width > 4096u ||
        w[5] > 0x2000u || w[5] * 8u < width * 4u || w[1] < lo || w[1] - lo >= len)
        return 0;
    lines = (lines + 15u) & ~15u;       /* the chip writes whole blocks of 16 lines (Run 210: past the end of a picture of 300) */
    return lines * w[5] * 8u <= len - (w[1] - lo);
}

/* A job may only be started on processors that exist, and only write inside its program's memory.
 * wb: three outputs of 12 words; [0] = type (0 = off), [1] = address.  checked: outputs found good already (bits). */
int j3_mali_job_ok(const struct pp_submit *p, uint32_t base_va, uint32_t size, uint32_t checked)
{
    uint32_t i;
    if (!p->num_pp || p->num_pp > PPS)
        return 0;
    for (i = 0; i < 3u; i++)
        if (!(checked & 1u << i) && p->wb[i * 12u] && p->wb[i * 12u + 1u] - base_va >= size)
            return 0;
    for (i = 0; i < p->num_pp; i++)
        if (p->plbu[i] - base_va >= size)
            return 0;
    return 1;
}

/* Geometry job of an app: vertex commands, tile commands, tile memory, each from-to, inside its own memory. */
int j3_mali_gp_ok(const uint32_t *gp, uint32_t base_va, uint32_t size)
{
    uint32_t i;
    for (i = 0; i < 6u; i += 2u)
        if (gp[i] != gp[i + 1u] &&
            (gp[i] < base_va || gp[i + 1u] < gp[i] || gp[i + 1u] - base_va > size))
            return 0;
    return 1;
}

#ifndef J3_HOST_TEST
uint32_t j3_mali_publish(void);
#ifndef J3_GL
uint32_t j3_mali_publish(void) { return 0; }
volatile uint32_t j3_scan_binds, j3_mali_stat[8], j3_mali_perf[10], j3_mali_cycles[2];
uint32_t j3_scan_lookup(uint32_t surf) { (void)surf; return 0; }
uint32_t j3_mali_queued(void) { return 0; }
int j3_mali_done(uint32_t seq) { (void)seq; return 1; }
#else
#define GPU_PA      0x60000000u
#define M_L2        0x1000u
#define M_MMU(i)    (0x3000u + 0x1000u * (i))   /* 0 = geometry, 1 and 2 = pixel processors */
#define M_PP(i)     (0x8000u + 0x2000u * (i))
#define PP_STATUS   0x1008u
#define PP_CTRL     0x100cu
#define PP_RAW      0x1020u
#define PP_CLEAR    0x1024u
#define PP_MASK     0x1028u
#define PP_LIMIT    0x1088u
#define PP_ERRORS   0x0f18u
#define GP_CMD      0x20u
#define GP_RAW      0x24u
#define GP_CLEAR    0x28u
#define GP_MASK     0x2cu
#define GP_ERRORS   0x706e44u
#define GP_NO_ROOM  0x4u
#define MS(n)       ((n) * 32768u / 1000u + 1u)

#define ml_io_map         ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
#define ioservice_start    ((int  (*)(void *, void *))0x80332405)
#define ioservice_stop     ((void (*)(void *, void *))0x80332409)
#define ioservice_register ((void (*)(void *, uint32_t))0x80333001)
#define ioreg_set_prop_str ((int  (*)(void *, const char *, const char *))0x8032e299)
#define iomem_with_phys    ((void *(*)(uint32_t, uint32_t, uint32_t))0x8035a161)
#define iolock_alloc       ((void *(*)(void))0x8032969d)
#define iolock_mach        ((void *(*)(void *))0x80329749)
#define mtx_lock           ((void (*)(void *))0x800c2ae9)
#define mtx_unlock         ((void (*)(void *))0x800c2b79)
#define mtx_sleep          ((int (*)(void *, uint32_t, void *, uint32_t))0x80026db9)
#define wakeup             ((int (*)(void *, int, int))0x8002ca11)
#define iosleep            ((void (*)(uint32_t))0x80328fd1)
#define thread_start       ((int (*)(void (*)(void *, int), void *, void **))0x80042c15)
#define bzero_phys         ((void (*)(uint64_t, uint32_t))0x800c0f5d)
#define proc_selfname      ((void (*)(char *, int))0x802a7451)

#define KR_OK        0u
#define KR_NO_MEMORY 0xe00002bdu
#define KR_BAD_ARG   0xe00002c2u
#define KR_UNSUPP    0xe00002c7u
#define KR_IO        0xe00002cau
#define KIO_INOUT    3u
#define KIO_WCOMB    0x400u             /* write combining: the chip sees what the CPU writes */

struct ext_args {
    uint32_t version, selector, async_port;
    uint64_t *async_ref;
    uint32_t async_ref_cnt;
    const uint64_t *scalar_in;
    uint32_t scalar_in_cnt;
    const void *struct_in;
    uint32_t struct_in_cnt;
    void *struct_in_desc;
    uint64_t *scalar_out;
    uint32_t scalar_out_cnt;
    void *struct_out;
    uint32_t struct_out_cnt;
};

extern uintptr_t gpt0;
extern volatile uint32_t j3_gpu_line, j3_dark;
extern void j3_status_line(const char *s);

static uintptr_t gpu;
static volatile uint32_t *tab, *status;
static uint32_t pt_used;
static void *mtx, *service;
static volatile uint32_t ready, hidden = 1;
/* recent: an app's last jobs (at most APP_JOBS wait at a time, so that the screen gets its turn) */
#define APP_JOBS   3u
#define APP_FAILS  3u                   /* after so many failed jobs an app gets no more */
static struct { void *uc; uint32_t recent[APP_JOBS], n, fails, parts; } client[CLIENTS];

/* jobs waiting for the worker */
#define QLEN 16u
struct job { uint32_t kind, seq, app; struct gpp_submit r; };    /* kind: 1 geometry, 2 pixels, 3 both; app: its part, 0 = the screen */
static struct job queue[QLEN];
static volatile uint32_t q_head, q_tail, busy, done_seq, enq_seq, worker_on, last_err;
static volatile uint32_t zap;           /* page tables changed: the chip forgets what it remembers of them before the next job */
static uint32_t job_limit;              /* ticks a job may take: 2 s, for an app 0.5 s (the screen stands still meanwhile) */
/* counters for the log: jobs, failed, last error, last status, geometry ticks, pixel ticks, fault address */
volatile uint32_t j3_mali_stat[8];

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v)
{
    *(volatile uint32_t *)a = v;
    __asm__ volatile("dsb" ::: "memory");
}
static inline uint32_t ticks(void) { return ~rd(gpt0 + 0x30u); }

/* Spin for a short while, then let other threads run between looks. */
static int wait_reg(uintptr_t a, uint32_t mask, uint32_t want, uint32_t limit)
{
    uint32_t t0 = ticks(), t;
    for (;;) {
        t = ticks() - t0;
        if ((rd(a) & mask) == want)
            return 0;
        if (t >= limit)
            return -1;
        if (t > MS(4))
            iosleep(1);
    }
}

static int l2_clear(void)
{
    wr(gpu + M_L2 + 0x10u, 1u);
    return wait_reg(gpu + M_L2 + 0x08u, 1u, 0, MS(10));
}

static uint32_t stuck;                  /* a part did not take its reset: chip_restart() */
static int mmu_on(uint32_t i)
{
    uintptr_t m = gpu + M_MMU(i);
    wr(m + 8u, 6u);
    if (wait_reg(m, ~0u, 0, MS(10)))
        return -1;
    wr(m + 0x1cu, 0);
    wr(m, WORK_PA);
    wr(m + 8u, 4u);
    wr(m + 8u, 0);
    return wait_reg(m + 4u, 1u, 1u, MS(10));
}

static int pp_reset(uint32_t i)
{
    uintptr_t p = gpu + M_PP(i);
    uint32_t t0;
    wr(p + PP_LIMIT, 0xc0ffe000u);
    wr(p + PP_MASK, 0);
    wr(p + PP_CTRL, 1u);
    (void)wait_reg(p + PP_STATUS, 1u << 4, 1u << 4, MS(10));    /* reset it even if its bus does not stop (Run 208) */
    wr(p + PP_CTRL, 1u << 5);
    t0 = ticks();
    do {
        wr(p + PP_LIMIT, 0xc01a0000u);
        if (ticks() - t0 > MS(10))
            return -1;
    } while (rd(p + PP_LIMIT) != 0xc01a0000u);
    wr(p + PP_LIMIT, 0);
    wr(p + PP_CLEAR, 0x1fffu);
    return 0;
}

static int gp_reset(void)
{
    wr(gpu + GP_MASK, 0);
    wr(gpu + GP_CLEAR, 1u << 19);
    wr(gpu + GP_CMD, 1u << 10);
    if (wait_reg(gpu + GP_RAW, 1u << 19, 1u << 19, MS(10)))
        return -1;
    wr(gpu + GP_CLEAR, 0x7fffffu);
    return 0;
}

/* After an error: what went wrong, then put that part back into a known state. */
static uint32_t fail(uint32_t code, uint32_t mmu, uint32_t raw)
{
    /* error: the last one 7:0, the first one 15:8, its page table unit's status 23:16 and events 31:24; status word and
     * fault address: of the first one (Run 208 only had the last) */
    if (!j3_mali_stat[1]++) {
        j3_mali_stat[2] = code << 8 | (rd(gpu + M_MMU(mmu) + 4u) & 0xffu) << 16 | rd(gpu + M_MMU(mmu) + 0x14u) << 24;
        j3_mali_stat[3] = raw;
        j3_mali_stat[6] = rd(gpu + M_MMU(mmu) + 0x0cu);    /* until Run 209 0x10, which always reads 0 */
    }
    j3_mali_stat[2] = (j3_mali_stat[2] & ~0xffu) | (code & 0xffu);
    if (rd(gpu + M_MMU(mmu) + 0x14u) & 3u && mmu_on(mmu))
        stuck = 1;
    if (mmu ? pp_reset(mmu - 1u) : gp_reset())
        stuck = 1;
    if (code == 0x20u)
        stuck = 1;
    return code;
}

/* Watch the chip this long before sleeping.  Run 166: a full-screen picture keeps it busy for 3 to 8 ms, but a
 * sleep of "1 ms" took 5 to 27 ms on average, so pictures took 10 to 33 ms. */
#define SPIN MS(12)
static uint32_t run_gp(const uint32_t *r)
{
    uint32_t cmd = (r[0] != r[1] ? 1u : 0u) | (r[2] != r[3] ? 2u : 0u), i, raw, t0, t;
    if (!cmd)
        return 0;
    if (gp_reset())
        return fail(0x90u, 0, 0);
    for (i = 0; i < 6u; i++)
        wr(gpu + 4u * i, r[i]);
    wr(gpu + GP_CMD, 1u << 4);
    wr(gpu + GP_CMD, cmd);
    t0 = ticks();
    for (;;) {
        t = ticks() - t0;
        raw = rd(gpu + GP_RAW);
        if (raw & GP_ERRORS)            /* 0x94: only the room for the geometry was too small, nothing else */
            return fail((raw & GP_ERRORS) == GP_NO_ROOM ? 0x94u : 0x93u, 0, raw);
        if ((raw & cmd) == cmd)
            break;
        if (t > job_limit)
            return fail(0x92u, 0, raw);
        if (t > SPIN)
            iosleep(1);
    }
    wr(gpu + GP_CLEAR, 0x7fffffu);
    j3_mali_stat[4] += t;
    return 0;
}

/* Clock: 256 MHz while starting (gpu.c), 384 MHz after the first job (Run 163: no failures).  Only between jobs.
 * After any failed job back to 256 MHz for good. */
#define GPU_APB_PA  0x60100000u
#define CLK_LOW     2u
#define CLK_HIGH    4u
#define CLK_WAIT    0u
/* for the log: [4..7] full-screen jobs, their ticks, other jobs, their ticks;
 * [8] clock register, [9] low half: sleeps while waiting for pixels; high half: the chip was finished first */
volatile uint32_t j3_mali_perf[10], j3_mali_cycles[2];
static uintptr_t apb, pmu;
static uint32_t clk_high, clk_t0;

static void set_clock(uint32_t sel)
{
    uint32_t t0;
    wr(apb + 4u, (rd(apb + 4u) & ~0x37u) | sel);
    __asm__ volatile("dsb" ::: "memory");
    for (t0 = ticks(); ticks() - t0 < 5u;)      /* Samsung waits 100 us */
        ;
    j3_mali_perf[8] = rd(apb + 4u);
}
static void clock_step(uint32_t failed)
{
    static uint32_t given_up;
    if (J3_GL < 2 || !apb || given_up)
        return;
    if (failed) {
        given_up = 1;
        clk_high = 0;
        set_clock(CLK_LOW);
    } else if (!clk_high && ticks() - clk_t0 > CLK_WAIT) {
        clk_high = 1;
        set_clock(CLK_HIGH);
    }
}

/* Page tables, cache and all cores from the start; 0 = they answer. */
static int chip_on(void)
{
    uint32_t i;
    if (l2_clear())
        return -2;
    wr(gpu + M_L2 + 0x1cu, 3u);
    wr(gpu + M_L2 + 0x18u, 0x1cu);
    for (i = 0; i < 1u + PPS; i++)
        if (mmu_on(i))
            return -3;
    for (i = 0; i < PPS; i++)
        if (pp_reset(i))
            return -4;
    return 0;
}

/* Run 208: a pixel core hung, did not take its own reset, and every picture after it failed.  So the whole chip: first its
 * reset line, then off and on, as gpu.c switches it on.  Worker only, between jobs. */
#define PMU_APB_PA   0x402b0000u
#define PMU_GPU_CFG  0x20u              /* bit 25: off */
#define PMU_SOFT_RST 0xb0u              /* bit 4: graphics */
#define PMU_STATUS0  0xbcu              /* 27:24: 0 = on */
#define PMU_SET      0x1000u
#define PMU_CLR      0x2000u
static uint32_t restarts;
static int chip_restart(void)
{
    uint32_t off, way;
    int e = -1;
    if (!pmu || !apb)
        return -1;
    restarts++;
    for (way = 0; way < 2u && e; way++) {
        wr(pmu + PMU_SET + PMU_SOFT_RST, 1u << 4);
        if (way) {
            wr(pmu + PMU_SET + PMU_GPU_CFG, 1u << 25);
            iosleep(5);
            wr(pmu + PMU_CLR + PMU_GPU_CFG, 1u << 25);
        }
        iosleep(2);
        if (wait_reg(pmu + PMU_STATUS0, 0xfu << 24, 0, MS(20)))
            continue;
        wr(pmu + PMU_CLR + PMU_SOFT_RST, 1u << 4);
        iosleep(2);
        set_clock(CLK_LOW);
        clk_high = 0;
        clk_t0 = ticks();
        wr(gpu + 0x200cu, 0);           /* the chip's own power switch, see gpu.c */
        wr(gpu + 0x201cu, 0xffffu);
        off = rd(gpu + 0x2008u);
        if (off) {
            wr(gpu + 0x2018u, 1u);
            wr(gpu + 0x2000u, off);
            if (wait_reg(gpu + 0x2010u, 1u, 1u, MS(20)))
                continue;
            wr(gpu + 0x2018u, 1u);
        }
        e = chip_on();
    }
    /* for the log: restarts 14:9, 15 = the last one did not help */
    j3_mali_stat[7] = (j3_mali_stat[7] & 0xffff01ffu) | restarts << 9 | (e ? 0x8000u : 0);
    stuck = e != 0;                     /* then again after the next job */
    return e;
}

static uint32_t run_pp(const struct pp_submit *p)
{
    static struct nap_hist naps[2];     /* full screen, smaller */
    uint32_t i, j, raw, t0, t, kind, left = 0, err = 0;
    for (i = 0; i < p->num_pp; i++)
        if (pp_reset(i))
            return fail(0x40u + i, 1u + i, 0);  /* it sets stuck */
    for (i = 0; i < p->num_pp; i++) {
        uintptr_t b = gpu + M_PP(i);
        for (j = 0; j < 23u; j++)
            wr(b + 4u * j, j == 0 ? p->plbu[i] : j == 12u ? p->stack[i] : p->frame[j]);
        for (j = 0; j < 36u; j++)
            wr(b + 0x100u * (1u + j / 12u) + 4u * (j % 12u), p->wb[j]);
        wr(b + PP_CLEAR, 0x1fffu);
        if (!i) {                       /* pixel core 0 counts its working cycles and bus reads (Mali-400 sources 0, 2) */
            wr(b + 0x1080u, 0); wr(b + 0x1084u, 0); wr(b + 0x1088u, ~0u); wr(b + 0x1080u, 1u);
            wr(b + 0x10a0u, 0); wr(b + 0x10a4u, 2u); wr(b + 0x10a8u, ~0u); wr(b + 0x10a0u, 1u);
        }
        wr(b + PP_CTRL, 1u << 6);
        left |= 1u << i;
    }
    t0 = ticks();
    /* Run 173: asking all the time cost a third of a core during app launches.  Sleep first, for a time after which the
     * chip is still at work, going by the last pictures of this kind. */
    kind = (p->frame[10] + 1u) * (p->frame[11] + 1u) >= 720u * 1280u ? 0u : 1u;
    i = nap_ms(nap_expect(&naps[kind]));
    if (i) {
        iosleep(i);
        for (raw = 0, i = 0; i < p->num_pp; i++)
            raw |= !(rd(gpu + M_PP(i) + PP_RAW) & 1u);
        j3_mali_perf[9] += raw ? 1u : 0x10001u;
    }
    while (left) {
        t = ticks() - t0;
        for (i = 0; i < p->num_pp; i++) {
            if (!(left & 1u << i))
                continue;
            raw = rd(gpu + M_PP(i) + PP_RAW);
            if (raw & PP_ERRORS)
                err = fail(0xb0u + i, 1u + i, raw);
            else if (!(raw & 1u) && rd(gpu + M_MMU(1u + i) + 0x14u) & 3u)
                err = fail(0xc0u + i, 1u + i, raw);     /* an address it may not use: it would wait for ever */
            else if (!(raw & 1u) && t > job_limit)
                err = fail(0xa0u + i, 1u + i, raw);
            else if (!(raw & 1u))
                continue;
            wr(gpu + M_PP(i) + PP_CLEAR, 0x1fffu);
            left &= ~(1u << i);
        }
        if (left && t > SPIN) {
            iosleep(1);
        }
    }
    t = ticks() - t0;
    if (!err)
        nap_note(&naps[kind], t);
    j3_mali_stat[5] += t;
    /* frame[10], [11]: width - 1, height - 1 */
    i = 4u + ((p->frame[10] + 1u) * (p->frame[11] + 1u) >= 720u * 1280u ? 0u : 2u);
    j3_mali_perf[i]++;
    j3_mali_perf[i + 1u] += t;
    if (i == 4u) {                      /* full screen: thousands of cycles, thousands of bus reads */
        j3_mali_cycles[0] += rd(gpu + M_PP(0) + 0x108cu) >> 10;
        j3_mali_cycles[1] += rd(gpu + M_PP(0) + 0x10acu) >> 10;
    }
    return err;
}

extern void j3_flip_drawn(void);           /* disp.c */
static uint32_t run_job(const struct job *j)
{
    uint32_t err;
    __asm__ volatile("dsb" ::: "memory");
    j3_mali_stat[0]++;
    if (zap) {                          /* the chip is idle here */
        uint32_t i;
        zap = 0;
        __asm__ volatile("dsb" ::: "memory");
        for (i = 0; i < 1u + PPS; i++)
            wr(gpu + M_MMU(i) + 8u, 4u);
    }
    if (l2_clear())
        return fail(0x20u, 0, 0);
    if (j->kind & 1u) {
        err = run_gp(j->r.gp);
        if (err)
            return err;
        if (j->kind & 2u && l2_clear())
            return fail(0x20u, 0, 0);
    }
    return j->kind & 2u ? run_pp(&j->r.pp) : 0;
}

static void copy_words(void *d, const void *s, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n / 4u; i++)
        ((uint32_t *)d)[i] = ((const uint32_t *)s)[i];
}

extern uint32_t j3_flip_use(uint32_t pa);
extern volatile uint32_t j3_front[3];

/* The screen's own pictures: not into one that the panel is still reading.  It moves on at its next frame, within 17 ms. */
static void wait_panel(const struct job *j)
{
    uint32_t i, k, use, t0 = ticks();
    if (j->app || !(j->kind & 2u))
        return;
    for (i = 0; i < 3u; i++) {
        uint32_t off = j->r.pp.wb[i * 12u + 1u] - POOL_VA;
        if (!j->r.pp.wb[i * 12u] || off >= POOL_LEN)
            continue;
        for (k = 0; (use = j3_flip_use(POOL_PA + off)) == 1u && k < 40u; k++)
            iosleep(1);
        if (k) {
            t0 = ticks() - t0;
            j3_front[0]++;
            if (t0 > j3_front[1])
                j3_front[1] = t0;
            return;
        }
        if (use == 2u)
            j3_front[2]++;
    }
}

static void worker(void *arg, int r)
{
    static struct job j;
    (void)arg; (void)r;
    mtx_lock(mtx);
    for (;;) {
        while (q_head == q_tail) {
            busy = 0;
            wakeup((void *)&done_seq, 0, 0);
            mtx_sleep(mtx, 0, (void *)&q_head, 0);
        }
        busy = 1;
        copy_words(&j, &queue[q_tail % QLEN], sizeof(j));
        q_tail++;
        mtx_unlock(mtx);
        int err;
        job_limit = j.app ? MS(500) : MS(2000);
        if (J3_GL >= 2)
            wait_panel(&j);
        err = run_job(&j);
        if (stuck && restarts < 50u)
            chip_restart();
        if (!j.app || !err)             /* an app's mistake does not slow down the screen */
            clock_step(err);
        mtx_lock(mtx);
        if (!j.app)
            last_err = err;
        else if (err && err != 0x94)    /* too much geometry costs the program that picture, not its graphics (Run 214) */
            client[j.app].fails++;
        done_seq = j.seq;
        if (J3_GL >= 2)
            j3_flip_drawn();
        __asm__ volatile("dsb" ::: "memory");
        status[0] = j.seq;
        wakeup((void *)&done_seq, 0, 0);
    }
}

/* with the lock held */
static void wait_seq(uint32_t seq);
/* Until there is room for one more job.  Done before a job is checked, so that what was checked still holds when it is
 * queued: after this put_job does not give up the lock. */
static void make_room(uint32_t app)
{
    for (;;) {
        uint32_t seq = app ? client[app].recent[client[app].n % APP_JOBS] : done_seq;
        if ((int32_t)(done_seq - seq) < 0 && (busy || q_head != q_tail))
            wait_seq(seq);
        else if (q_head - q_tail >= QLEN)
            mtx_sleep(mtx, 0, (void *)&done_seq, 0);
        else
            return;
    }
}
static uint32_t put_job(uint32_t kind, const uint32_t *gp, const struct pp_submit *pp, uint32_t app)
{
    struct job *j;
    make_room(app);
    j = &queue[q_head % QLEN];
    if (!++enq_seq)
        enq_seq = 1;
    j->kind = kind;
    j->seq = enq_seq;
    j->app = app;
    if (app)
        client[app].recent[client[app].n++ % APP_JOBS] = enq_seq;
    if (gp)
        copy_words(j->r.gp, gp, sizeof(j->r.gp));
    if (pp)
        copy_words(&j->r.pp, pp, sizeof(j->r.pp));
    busy = 1;
    __asm__ volatile("dsb" ::: "memory");   /* this core's write-combined data, before the other core starts it */
    q_head++;
    wakeup((void *)&q_head, 0, 0);
    return enq_seq;
}

static void wait_seq(uint32_t seq)
{
    while ((int32_t)(done_seq - seq) < 0 && (busy || q_head != q_tail))
        mtx_sleep(mtx, 0, (void *)&done_seq, 0);
}

/* gpu.c has powered and identified the chip. */
static int mali_init(void)
{
    uint32_t i;
    int e;
    void *th = 0, *l;
    if (ready)
        return 0;
    gpu = ml_io_map(GPU_PA, 0x10000u);
    apb = ml_io_map(GPU_APB_PA, 0x1000u);
    pmu = ml_io_map(PMU_APB_PA, 0x4000u);
    clk_t0 = ticks();
    if (apb)
        j3_mali_perf[8] = rd(apb + 4u);
    tab = (volatile uint32_t *)ml_io_map(WORK_PA, WORK_LEN);
    status = (volatile uint32_t *)ml_io_map(STATUS_PA, 0x1000u);
    l = mtx ? 0 : iolock_alloc();
    if (l)
        mtx = iolock_mach(l);
    if (!gpu || !tab || !status || !mtx)
        return -1;
    for (i = 0; i < WORK_LEN / 4u; i++)
        tab[i] = 0;
    status[0] = 0;
    if (J3_GL >= 2) {
        bzero_phys(BLANK_PA, 0x1000u);
        if (j3_mali_share_init(tab, WORK_PA, &pt_used))
            return -1;
    }
    e = chip_on();
    if (e)
        return e;
    if (!worker_on) {
        if (thread_start(worker, 0, &th))
            return -5;
        worker_on = 1;
    }
    ready = 1;
    return 0;
}

/* ---- IOKit side: these replace methods of Apple's SGXDriver543 and its user client ---- */
int exy_sgx_start(void *self, void *provider)
{
    if (!ioservice_start(self, provider))
        return 0;
    ioreg_set_prop_str(self, "IOUserClientClass", "IMGSGXSharedUserClient");
    service = self;                     /* not announced yet: see j3_mali_publish */
    return 1;
}

/* From gpu.c when the contact test has passed.  0 or 0x3xx. */
uint32_t j3_mali_publish(void)
{
    int e = service ? mali_init() : -9;
    j3_mali_stat[7] = 0x100u | ((uint32_t)-e & 0xffu);
    if (!e && hidden) {
        hidden = 0;
        ioservice_register(service, 0);
    }
    return e ? 0x300u | (uint32_t)-e : 0;
}

/* Finished pictures of backboardd: first page of the IOSurface -> the memory the chip drew it in.  disp.c shows
 * that memory instead of the IOSurface, whose own memory stays empty. */
#define SCANOUTS 16u
static volatile struct { uint32_t surf, pa, shown; } scan[SCANOUTS];     /* shown: iOS has put it on the panel */
static uint32_t scan_next;
volatile uint32_t j3_scan_binds;

uint32_t j3_scan_lookup(uint32_t surf)
{
    uint32_t i;
    for (i = 0; surf && i < SCANOUTS; i++)
        if (scan[i].surf == surf) {
            scan[i].shown = 1;
            return scan[i].pa;
        }
    return 0;
}
/* everything queued so far; is it finished? */
uint32_t j3_mali_queued(void) { return enq_seq; }
int j3_mali_done(uint32_t seq) { return !ready || (int32_t)(done_seq - seq) >= 0; }

#define cur_task       ((void *(*)(void))0x8003f97d)
#define task_pmap      ((void *(*)(void *))0x800517dd)
#define pmap_find_phys ((uint32_t (*)(void *, uint32_t, uint32_t))0x800b7cd5)
#define PICTURE_LEN    0x384000u        /* 720 x 1280 x 4 */

int j3_scan_ok(uint32_t pa)
{
    return !(pa & 0xfffu) && pa >= POOL_PA && pa <= POOL_PA + BB_SLOTS * APP_POOL - PICTURE_LEN;
}
static uint32_t scan_bind(uint32_t va, uint32_t pa, uint64_t *out)
{
    void *task = cur_task(), *pm = task ? task_pmap(task) : 0;
    uint32_t surf, i, k = SCANOUTS;
    if (!va || va >= 0x80000000u || !j3_scan_ok(pa) || !pm)
        return KR_BAD_ARG;
    surf = pmap_find_phys(pm, va, 0u) << 12;
    if (surf < 0x80000000u || surf >= 0x9eb00000u)
        return KR_BAD_ARG;
    for (i = 0; i < SCANOUTS; i++)
        if (scan[i].surf == surf && scan[i].pa == pa) {     /* known pair: bit 0 says whether it has been shown */
            if (out)
                *out = surf | scan[i].shown;
            return KR_OK;
        }
    for (i = 0; i < SCANOUTS; i++)
        if (scan[i].surf == surf || scan[i].pa == pa) {     /* a reused surface or picture: only one pair stays */
            scan[i].surf = 0;
            k = i;
        }
    for (i = 0; k == SCANOUTS && i < SCANOUTS; i++)
        if (!scan[i].surf)
            k = i;
    /* Full: the oldest one that was never on the panel.  Run 169 also threw out the display's own surfaces after a few
     * app pictures; iOS then showed their own memory, with the start-up picture (Apple logo) still in it. */
    for (i = 0; k == SCANOUTS && i < SCANOUTS; i++) {
        uint32_t n = (scan_next + i) % SCANOUTS;
        if (!scan[n].shown) {
            k = n;
            scan_next = n + 1u;
        }
    }
    if (k == SCANOUTS)
        k = scan_next++ % SCANOUTS;
    scan[k].surf = 0;
    __asm__ volatile("dmb" ::: "memory");
    scan[k].pa = pa;
    scan[k].shown = 0;
    __asm__ volatile("dmb" ::: "memory");
    scan[k].surf = surf;
    j3_scan_binds++;
    if (out)
        *out = surf;
    return KR_OK;
}

/* 1 = the test, for everything; 2 = SpringBoard, for the torch only */
static int is_named(const char *want, uint32_t len)
{
    char n[20];
    uint32_t i;
    for (i = 0; i < sizeof(n); i++)
        n[i] = 0;
    proc_selfname(n, sizeof(n));
    for (i = 0; i < len; i++)
        if (n[i] != want[i])
            return 0;
    return 1;
}
static int allowed(void)
{
#if J3_GL >= 2
    if (is_named("backboardd", 11u))
        return 1;
    if (is_named("j3gltest", 9u))       /* draws on the screen by itself */
        return 0;
    if (!is_named("SpringBoard", 12u))  /* every other program: draws into its own memory only */
        return 3;
#else
    if (is_named("j3gltest", 9u))
        return 1;
#endif
    return is_named("SpringBoard", 12u) ? 2 : 0;
}
extern int j3_torch_set(uint32_t want);
extern void j3_bright_set(uint32_t level);
extern void j3_power_read(uint64_t *out);
static void *torch_uc;

static uint32_t part_len(int s) { return J3_GL >= 2 && !s ? BB_SLOTS * APP_POOL : client[s].parts > 1u ? client[s].parts * APP_POOL : APP_POOL; }

int exy_mali_uc_start(void *self, void *provider)
{
    if (!ready || !allowed() || !ioservice_start(self, provider))
        return 0;
    /* Apple's clientClose ends the connection only if this is set (0x80de0ba4); without it exy_mali_uc_stop never ran. */
    *(void **)((uint8_t *)self + 0x90) = provider;
    return 1;
}

/* Nobody may read what the last program left behind. Page by page: each one is mapped with interrupts off. */
#define WIPING ((void *)1)
#define JOINED ((void *)2)            /* belongs to the program with the part before it */
static void wipe(int s)
{
    uint32_t pa = POOL_PA + (uint32_t)s * APP_POOL, end = pa + part_len(s), t = ticks();
    for (; pa < end; pa += 0x1000u)
        bzero_phys(pa, 0x1000u);
    j3_mali_stat[7] = (j3_mali_stat[7] & 0xffffu) | ((ticks() - t) >> 5) << 16;    /* about ms, for the log */
}

/* ---- pictures of apps, read by the chip where they are ----
 * backboardd asks with the address of a picture it has open.  An IOMemoryDescriptor keeps the memory in place and
 * alive until backboardd has let go and the chip has finished every job up to then, also if the app is gone. */
#define SH_FREE  0u
#define SH_LIVE  1u
#define SH_DYING 2u                     /* let go; the chip may still read it for job `seq` */
static struct { uint32_t state, va, len, first, last, seq, owner, used; void *md; } share[SHARES];   /* owner: part of the pool */
static uint32_t share_count;
static volatile uint32_t share_busy;    /* one at a time; the lock itself is not held while iOS works */
#define md_range   ((void *(*)(uint64_t, uint64_t, uint32_t, void *))0x8035a049)      /* IOMemoryDescriptor::withAddressRange */
#define md_prepare ((int (*)(void *, uint32_t))0x8035d1e5)
#define md_done    ((int (*)(void *, uint32_t))0x8035d26d)
#define md_segment ((uint64_t (*)(void *, uint32_t, uint32_t *, uint32_t))0x8035bf29)
#define os_release ((void (*)(void *))0x80306db1)
#define DIR_OUT    2u                   /* the chip only reads */
#define DIR_BOTH   3u
#define NO_MAPPER  0x800u
#define XNU_RAM(pa) ((pa) >= 0x80000000u && (pa) < 0x9eb00000u)

/* What the CPU still holds in its caches of this picture goes to RAM, and it forgets it: otherwise old lines could land on
 * top of what the chip draws, or be read instead of it.  XNU sees its RAM at the same addresses. */
static void share_clean(uint32_t i)
{
    volatile uint32_t *t = tab + ((tab[(SHARE_VA >> 22) + i] & ~0xfffu) - WORK_PA) / 4u;
    uint32_t o, a, pa;
    for (o = 0; o < share[i].len; o += 0x1000u) {
        pa = t[o >> 12] & ~0xfffu;
        if (XNU_RAM(pa))
            for (a = pa; a < pa + 0x1000u; a += 64u)
                __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb" ::: "memory");
}

static void md_free(void *md)
{
    md_done(md, DIR_OUT);
    os_release(md);
}

/* with the lock held: one that nobody needs any more, to be freed by the caller without the lock */
static void *share_reap(void)
{
    uint32_t i, o;
    for (i = 0; i < SHARES; i++)
        if (share[i].state == SH_DYING && (int32_t)(done_seq - share[i].seq) >= 0) {
            void *md = share[i].md;
            for (o = 0; o < share[i].len; o += 0x1000u)
                j3_mali_share_page(tab, WORK_PA, i, o, BLANK_PA, PAGE_READ);
            __asm__ volatile("dsb" ::: "memory");
            zap = 1;
            share[i].md = 0;
            share[i].state = SH_FREE;
            return md;
        }
    return 0;
}

static void share_drop(uint32_t owner)
{
    uint32_t i;
    for (i = 0; i < SHARES; i++)
        if (share[i].state == SH_LIVE && share[i].owner == owner) {
            share[i].state = SH_DYING;
            share[i].seq = enq_seq;
        }
}

/* An app's outputs that lie in one of its own shared pictures, as bits. */
static uint32_t share_outputs(const struct pp_submit *p, uint32_t owner)
{
    uint32_t i, k, ok = 0;
    for (i = 0; i < 3u; i++) {
        k = (p->wb[i * 12u + 1u] - SHARE_VA) / SHARE_LEN;
        if (owner && p->wb[i * 12u] && p->wb[i * 12u + 1u] >= SHARE_VA && k >= BB_SHARES && k < SHARES &&
            share[k].state == SH_LIVE && share[k].owner == owner &&
            j3_mali_out_in(p, i, SHARE_VA + k * SHARE_LEN, share[k].len))
            ok |= 1u << i;
    }
    return ok;
}

/* with the lock held; gives it up in between.  owner 0 = backboardd: the chip reads; an app: the chip draws into it */
static uint32_t share_open(uint32_t owner, uint32_t va, uint32_t len, uint64_t *out)
{
    void *task = cur_task(), *pm = task ? task_pmap(task) : 0, *md, *old;
    uint32_t i, o, n, k = SHARES, first, last, ret = KR_OK, mine = 0, oldest = SHARES;
    uint32_t from = owner ? BB_SHARES : 0, to = owner ? SHARES : BB_SHARES, dir = owner ? DIR_BOTH : DIR_OUT;
    if (!pm || !va || !len || (va | len) & 0xfffu || len > SHARE_LEN || va >= 0x80000000u || len > 0x80000000u - va)
        return KR_BAD_ARG;
    while (share_busy)
        mtx_sleep(mtx, 0, (void *)&share_busy, 0);
    share_busy = 1;
    old = share_reap();
    first = pmap_find_phys(pm, va, 0u) << 12;
    last = pmap_find_phys(pm, va + len - 0x1000u, 0u) << 12;
    for (i = from; i < to; i++) {
        if (share[i].state == SH_LIVE && share[i].owner == owner) {
            if (share[i].va == va && share[i].len == len && share[i].first == first && share[i].last == last)
                break;                  /* known: its memory is held, so nothing else can be there now */
            mine++;
            if (oldest == SHARES || (int32_t)(share[i].used - share[oldest].used) < 0)
                oldest = i;
        }
        if (share[i].state == SH_FREE && k == SHARES)
            k = i;
    }
    if (i == to)
        i = SHARES;
    if (owner && i == SHARES && mine >= APP_KEEP) {     /* the app has new pictures: its oldest one goes */
        share[oldest].state = SH_DYING;
        share[oldest].seq = enq_seq;
    }
    mtx_unlock(mtx);
    if (old)
        md_free(old);
    if (!XNU_RAM(first) || !XNU_RAM(last))
        ret = KR_BAD_ARG;
    else if (i == SHARES && k == SHARES)
        ret = KR_NO_MEMORY;
    else if (i == SHARES) {
        i = k;
        md = md_range(va, len, dir, task);
        if (!md)
            ret = KR_NO_MEMORY;
        else if (md_prepare(md, dir)) {
            os_release(md);
            ret = KR_IO;
        } else {
            share[i].len = len;         /* not live yet, nobody else looks at it */
            for (o = 0; o < len && ret == KR_OK; o += 0x1000u) {
                uint64_t pa = md_segment(md, o, &n, NO_MAPPER);
                if (pa >> 32 || !XNU_RAM((uint32_t)pa) || n < 0x1000u || (!o && (uint32_t)pa != first) ||
                    (o == len - 0x1000u && (uint32_t)pa != last) ||
                    j3_mali_share_page(tab, WORK_PA, i, o, (uint32_t)pa, owner ? PAGE_FLAGS : PAGE_READ))
                    ret = KR_IO;
            }
            if (ret != KR_OK) {
                for (o = 0; o < len; o += 0x1000u)
                    j3_mali_share_page(tab, WORK_PA, i, o, BLANK_PA, PAGE_READ);
                md_free(md);
            } else {
                share[i].va = va;
                share[i].first = first;
                share[i].last = last;
                share[i].md = md;
                share[i].owner = owner;
            }
        }
    }
    if (ret == KR_OK)
        share_clean(i);
    mtx_lock(mtx);
    if (ret == KR_OK) {
        if (share[i].state == SH_FREE) {
            share[i].state = SH_LIVE;
            zap = 1;
        }
        share[i].used = ++share_count;
        *out = SHARE_VA + i * SHARE_LEN;
    }
    share_busy = 0;
    wakeup((void *)&share_busy, 0, 0);
    return ret;
}

/* which part of the pool; with the lock held */
static int slot_of(void *uc, int make)
{
    uint32_t i;
    for (i = 0; i < CLIENTS; i++)
        if (client[i].uc == uc)
            return (int)i;
#if J3_GL >= 2
    if (make && allowed() == 1) {       /* the screen's part is for backboardd only; a restarted one takes over */
        client[0].uc = uc;
        share_drop(0);
        return 0;
    }
#endif
    if (make) {                         /* Maps gets three parts if it can: 3D roads filled one (Run 212), Satellite two (Run 215) */
        uint32_t taken = 0, first = J3_GL >= 2 ? BB_SLOTS : 0u, parts = J3_GL >= 2 && is_named("Maps", 5u) ? 3u : 1u;
        int at;
        for (i = 0; i < CLIENTS; i++)
            taken |= client[i].uc ? 1u << i : 0u;
        while ((at = j3_mali_find_parts(taken, first, CLIENTS, parts)) < 0 && parts > 1u)
            parts--;
        if (at >= 0) {
            i = (uint32_t)at;
            client[i].uc = uc;
            client[i].parts = parts;
            for (uint32_t k = 1; k < parts; k++)
                client[i + k].uc = JOINED;
            client[i].fails = client[i].n = 0;
            for (uint32_t k = 0; k < APP_JOBS; k++)
                client[i].recent[k] = done_seq;
            return (int)i;
        }
    }
    return -1;
}

void exy_mali_uc_stop(void *self, void *provider)
{
    int s;
    *(void **)((uint8_t *)self + 0x90) = 0;
    if (self == torch_uc) {             /* SpringBoard is gone: no light without its button */
        torch_uc = 0;
        j3_torch_set(0);
    }
    if (ready) {
        mtx_lock(mtx);
        s = slot_of(self, 0);
        if (s >= 0) {
            wait_seq(enq_seq);
            while (share_busy)
                mtx_sleep(mtx, 0, (void *)&share_busy, 0);
            if (J3_GL >= 2)
                share_drop((uint32_t)s);
            if (J3_GL >= 2 && s) {      /* not with the lock: the screen goes on meanwhile */
                client[s].uc = WIPING;
                mtx_unlock(mtx);
                wipe(s);
                mtx_lock(mtx);
            }
            for (uint32_t k = 1; s && k < client[s].parts; k++)
                client[(uint32_t)s + k].uc = 0;
            client[s].parts = 1;
            client[s].uc = 0;           /* its page tables stay for the next owner */
            if (J3_GL >= 2 && !s) {
                uint32_t i;
                for (i = 0; i < SCANOUTS; i++)
                    scan[i].surf = 0;
            }
        }
        while (J3_GL >= 2 && s >= 0) {
            void *md = share_reap();
            if (!md)
                break;
            mtx_unlock(mtx);
            md_free(md);
            mtx_lock(mtx);
        }
        mtx_unlock(mtx);
    }
    ioservice_stop(self, provider);
}

/* Copy a picture from the program's memory to the bottom of the screen, above the text line. */
static uint32_t show(uint32_t pa, uint32_t w, uint32_t h, uint32_t base)
{
    volatile uint32_t *fb = (volatile uint32_t *)0x9eb74000u;
    static uint32_t *src;
    static uint32_t src_pa;
    uint32_t x, y;
    if (!w || !h || w > 720u || h > 400u || !j3_mali_range_ok(pa, (w * h * 4u + 0xfffu) & ~0xfffu, base, APP_POOL))
        return KR_BAD_ARG;
    if (src_pa != pa) {                 /* the test keeps to one buffer */
        if (src)
            return KR_BAD_ARG;
        src = (uint32_t *)ml_io_map(pa, 720u * 400u * 4u);
        if (!src)
            return KR_IO;
        src_pa = pa;
    }
    j3_gpu_line = 1246u - h;
    for (y = 0; y < h && !j3_dark; y++)
        for (x = 0; x < w; x++)
            fb[(1246u - h + y) * 720u + (720u - w) / 2u + x] = src[y * w + x];
    return KR_OK;
}

uint32_t exy_mali_external_method(void *self, uint32_t sel, struct ext_args *a, void *d, void *t, void *r)
{
    uint32_t base, va, size, ret = KR_OK, seq = 0, app, fails;
    int s;
    (void)d; (void)t; (void)r;
    if (!a || !ready)
        return a ? KR_IO : KR_BAD_ARG;
    if (sel == 50u) {                   /* torch: 0 = off, 1 to 10 */
        if (allowed() != 2 || !a->scalar_in || a->scalar_in_cnt < 1u)
            return KR_BAD_ARG;
        torch_uc = self;
        return j3_torch_set((uint32_t)a->scalar_in[0]) ? KR_IO : KR_OK;
    }
    if (sel == 52u) {                   /* what is switched on: read only */
        if (allowed() != 2 || !a->scalar_out || a->scalar_out_cnt < 16u)
            return KR_BAD_ARG;
        j3_power_read(a->scalar_out);
        a->scalar_out_cnt = 16;
        return KR_OK;
    }
    if (sel == 51u) {                   /* brightness, 0 to 1024 */
        if (allowed() != 1 || !a->scalar_in || a->scalar_in_cnt < 1u)
            return KR_BAD_ARG;
        j3_bright_set((uint32_t)a->scalar_in[0]);
        return KR_OK;
    }
    if (!(allowed() & 1))
        return KR_UNSUPP;
    mtx_lock(mtx);
    s = slot_of(self, 1);
    if (s < 0) {
        mtx_unlock(mtx);
        return KR_NO_MEMORY;
    }
    base = POOL_PA + (uint32_t)s * APP_POOL;
    va = POOL_VA + (uint32_t)s * APP_POOL;
    size = part_len(s);
    app = J3_GL >= 2 ? (uint32_t)s : 0;
    fails = client[s].fails;
    if (J3_GL >= 2 && s && client[s].fails >= APP_FAILS && (sel == 3u || sel == 4u || sel == 8u)) {
        mtx_unlock(mtx);
        return KR_IO;
    }
    if (app && (sel == 4u || sel == 8u))
        make_room(app);
    switch (sel) {
    case 0:                             /* what is there */
        if (!a->scalar_out || a->scalar_out_cnt < 4u) {
            ret = KR_BAD_ARG;
            break;
        }
        a->scalar_out[0] = 0x400u;
        a->scalar_out[1] = PPS;
        a->scalar_out[2] = base;
        a->scalar_out[3] = size;
        a->scalar_out_cnt = 4;
        break;
    case 2: {                           /* map (va, pa, size): only its own memory, at its fixed place */
        uint32_t i;
        if (!a->scalar_in || a->scalar_in_cnt < 3u ||
            !j3_mali_range_ok((uint32_t)a->scalar_in[1], (uint32_t)a->scalar_in[2], base, size) ||
            (uint32_t)a->scalar_in[0] != va + ((uint32_t)a->scalar_in[1] - base)) {
            ret = KR_BAD_ARG;
            break;
        }
        wait_seq(enq_seq);
        if (j3_mali_map(tab, WORK_PA, &pt_used, (uint32_t)a->scalar_in[0], (uint32_t)a->scalar_in[1],
                        (uint32_t)a->scalar_in[2])) {
            ret = KR_IO;
            break;
        }
        for (i = 0; i < 1u + PPS; i++)
            wr(gpu + M_MMU(i) + 8u, 4u);
        ret = l2_clear() ? KR_IO : KR_OK;
        break;
    }
    case 3:                             /* geometry only, wait for it */
        if (!a->struct_in || a->struct_in_cnt != 24u ||
            (J3_GL >= 2 && s && !j3_mali_gp_ok(a->struct_in, va, size))) {
            ret = KR_BAD_ARG;
            break;
        }
        seq = put_job(1u, a->struct_in, 0, app);
        wait_seq(seq);
        ret = (app ? client[s].fails != fails : last_err) ? KR_IO : KR_OK;
        break;
    case 4:                             /* pixels only */
        if (!a->struct_in || a->struct_in_cnt != sizeof(struct pp_submit) ||
            !j3_mali_job_ok(a->struct_in, va, size, share_outputs(a->struct_in, app))) {
            ret = KR_BAD_ARG;
            break;
        }
        seq = put_job(2u, 0, a->struct_in, app);
        break;
    case 8: {                           /* geometry, then pixels */
        const struct gpp_submit *q = a->struct_in;
        if (!q || a->struct_in_cnt != sizeof(*q) || !j3_mali_job_ok(&q->pp, va, size, share_outputs(&q->pp, app)) ||
            (J3_GL >= 2 && s && !j3_mali_gp_ok(q->gp, va, size))) {
            ret = KR_BAD_ARG;
            break;
        }
        seq = put_job(3u, q->gp, &q->pp, app);
        break;
    }
    case 7:                             /* (address of an IOSurface, memory of the finished picture) */
        if (J3_GL < 2 || s || !a->scalar_in || a->scalar_in_cnt < 2u)
            ret = KR_UNSUPP;
        else
            ret = scan_bind((uint32_t)a->scalar_in[0], (uint32_t)a->scalar_in[1],
                            a->scalar_out && a->scalar_out_cnt ? a->scalar_out : 0);
        break;
    case 6:                             /* text for the bottom line of the screen */
        if (J3_GL < 2 && a->struct_in && a->struct_in_cnt > 1u && a->struct_in_cnt <= 160u) {
            char b[44];
            uint32_t i;
            for (i = 0; i < sizeof(b) - 1u && i < a->struct_in_cnt && ((const char *)a->struct_in)[i] >= ' '; i++)
                b[i] = ((const char *)a->struct_in)[i];
            b[i] = 0;
            if (!j3_gpu_line)
                j3_gpu_line = 1248u;
            j3_status_line(b);
        }
        break;
    case 12:                            /* (address, length) of an app's picture -> where the chip can read it */
        if (J3_GL < 2 || s || !a->scalar_in || a->scalar_in_cnt < 2u || !a->scalar_out || !a->scalar_out_cnt)
            ret = KR_UNSUPP;
        else {
            ret = share_open(0, (uint32_t)a->scalar_in[0], (uint32_t)a->scalar_in[1], a->scalar_out);
            a->scalar_out_cnt = 1;
        }
        break;
    case 10:                            /* an app: (address, length) of its picture -> where the chip can draw into it */
        if (J3_GL < 2 || !s || !a->scalar_in || a->scalar_in_cnt < 2u || !a->scalar_out || !a->scalar_out_cnt)
            ret = KR_UNSUPP;
        else {
            ret = share_open((uint32_t)s, (uint32_t)a->scalar_in[0], (uint32_t)a->scalar_in[1], a->scalar_out);
            a->scalar_out_cnt = 1;
        }
        break;
    case 13: {                          /* backboardd no longer needs it */
        uint32_t i = a->scalar_in && a->scalar_in_cnt ? ((uint32_t)a->scalar_in[0] - SHARE_VA) / SHARE_LEN : SHARES;
        if (J3_GL < 2 || s || i >= BB_SHARES || share[i].state != SH_LIVE)
            ret = KR_BAD_ARG;
        else {
            share[i].state = SH_DYING;
            share[i].seq = enq_seq;
        }
        break;
    }
    case 9:                             /* wait until everything is finished */
        wait_seq(enq_seq);
        ret = (app ? client[s].fails != fails : last_err) ? KR_IO : KR_OK;
        break;
    case 20:                            /* wait for one job */
        if (!a->scalar_in || !a->scalar_in_cnt)
            ret = KR_BAD_ARG;
        else if ((int32_t)((uint32_t)a->scalar_in[0] - enq_seq) <= 0)
            wait_seq((uint32_t)a->scalar_in[0]);
        break;
    case 40:                            /* j3: show (pa, w, h) on the screen; w = 0 gives the screen back */
        if (!a->scalar_in || a->scalar_in_cnt < 3u)
            ret = KR_BAD_ARG;
        else if (!a->scalar_in[1])
            j3_gpu_line = 0;
        else
            ret = show((uint32_t)a->scalar_in[0], (uint32_t)a->scalar_in[1], (uint32_t)a->scalar_in[2], base);
        break;
    case 41: {                          /* j3: counters */
        uint32_t i;
        if (!a->struct_out || a->struct_out_cnt < sizeof(j3_mali_stat)) {
            ret = KR_BAD_ARG;
            break;
        }
        for (i = 0; i < 8u; i++)
            ((uint32_t *)a->struct_out)[i] = j3_mali_stat[i];
        if (J3_GL >= 2 && s) {          /* an app sees its own */
            ((uint32_t *)a->struct_out)[0] = client[s].n;
            ((uint32_t *)a->struct_out)[1] = client[s].fails;
        }
        a->struct_out_cnt = sizeof(j3_mali_stat);
        break;
    }
    default:
        ret = KR_UNSUPP;
    }
    if (ret == KR_OK && seq && sel != 3u && a->struct_out && a->struct_out_cnt >= 8u) {
        ((uint32_t *)a->struct_out)[0] = seq;
        ((uint32_t *)a->struct_out)[1] = done_seq;
        a->struct_out_cnt = 8u;
    }
    void *old = J3_GL >= 2 ? share_reap() : 0;
    mtx_unlock(mtx);
    if (old)
        md_free(old);
    return ret;
}

/* Memory for the program: 0 = its part of the pool, 2 = the page with the last finished job. */
uint32_t exy_mali_client_memory(void *self, uint32_t type, uint32_t *options, void **memory)
{
    uint32_t pa, len;
    int s;
    if (!memory || !ready || (type != 0 && type != 2u) || !(allowed() & 1))
        return KR_BAD_ARG;
    mtx_lock(mtx);
    s = slot_of(self, 1);
    mtx_unlock(mtx);
    if (s < 0)
        return KR_NO_MEMORY;
    pa = type ? STATUS_PA : POOL_PA + (uint32_t)s * APP_POOL;
    len = type ? 0x1000u : part_len(s);
    *memory = iomem_with_phys(pa, len, KIO_INOUT);
    if (!*memory)
        return KR_IO;
    if (options)
        *options = KIO_WCOMB;
    return KR_OK;
}
#endif
#endif
