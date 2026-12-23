/*
 * Mali-400 MP2: power-up, identification, and first drawing tests into private memory.  The CPU copies
 * the last picture to the screen.
 *
 * Off by default.  J3_GPU_TEST=1 powers and identifies the chip.  J3_GPU_TEST=2 then also lets each
 * pixel processor fill one small picture (gpu_job.h) and checks every pixel (worked in Run 155).
 * J3_GPU_TEST=3 then also draws one triangle (gpu_tri.h) with the geometry processor.  Touching a graphics
 * block that has no power or clock can stop the whole bus, so every step is checked before the next one.
 *
 * Power, reset and clock follow the GPL Samsung kernel for this phone (chip_x35l register headers,
 * scx35l-sp9830ied-clocks.dtsi).  Block layout and power-up of the Mali parts follow Linux lima and
 * gpu/mali400/mali400.c in square3ang/m0xnu.
 */
#include <stdint.h>

#define MALI_PP_COUNT 2u

/* What was read, and whether it is the chip we expect. */
struct gpu_share { uint32_t magic, step, err, pwr, pmu, gp_ver, pp_ver[MALI_PP_COUNT], l2_size, clk, raw, pixel; };
#define GPU_SHARE_OFF 0xf80u        /* in the commpage, between touch and buttons */
#define GPU_MAGIC     0x4a334750u   /* J3GP */
_Static_assert(sizeof(struct gpu_share) <= 0x30u, "commpage space; storage counters follow at 0xfb0");

/* 0 = Mali-400 with both pixel processors, otherwise a bit for each part that did not match. */
uint32_t j3_gpu_id_check(uint32_t gp, const uint32_t *pp)
{
    uint32_t i, bad = (gp >> 16) == 0x0b07u ? 0u : 1u;
    for (i = 0; i < MALI_PP_COUNT; i++)
        if ((pp[i] >> 16) != 0xcd07u)
            bad |= 2u << i;
    return bad;
}

#ifndef J3_HOST_TEST
void j3_gpu_start(void);
volatile uint32_t j3_gpu_line;       /* the test owns the screen from this row down; 0 = not running */
#ifndef J3_GPU_TEST
void j3_gpu_start(void) { }
#else
#define GPU_PA        0x60000000u
#define GPU_APB_PA    0x60100000u   /* +0 reset, +4 clock: select 2:0, divider 5:4 */
#define PMU_APB_PA    0x402b0000u
#define AON_APB_PA    0x402e0000u
#define PMU_GPU_CFG   0x20u         /* bit 25: force off */
#define PMU_SOFT_RST  0xb0u         /* bit 4: GPU */
#define PMU_STATUS0   0xbcu         /* 27:24: GPU state, 0 = on */
#define AON_EB0_GPU   (1u << 27)
/* scx35l-sp9830ied-clocks.dtsi: 0 = 153.6, 1 = 614.4, 2 = 256, 3 = 307.2, 4 = 384, 5 = 512 MHz.  Samsung's driver starts
 * with 256 and never changes a voltage.  mali.c goes higher later. */
#if J3_GL >= 2
#define CLK_START     2u
#else
#define CLK_START     0u
#endif
#define REG_SET       0x1000u       /* write-one-to-set and -clear aliases */
#define REG_CLR       0x2000u

#define M_GP_VERSION  0x006cu
#define M_L2_SIZE     0x1004u
#define M_PMU_UP      0x2000u
#define M_PMU_STATUS  0x2008u       /* bit set = that part is off */
#define M_PMU_MASK    0x200cu
#define M_PMU_RAW     0x2010u
#define M_PMU_CLEAR   0x2018u
#define M_PMU_DELAY   0x201cu
#define M_PP_VERSION(i) (0x9000u + 0x2000u * (i))
#define M_L2_STATUS   0x1008u
#define M_L2_COMMAND  0x1010u
#define M_L2_READS    0x1018u
#define M_L2_ENABLE   0x101cu
#define M_PPMMU(i)    (0x4000u + 0x1000u * (i)) /* +0 directory, +4 status, +8 command, +1c mask */
#define M_PP(i)       (0x8000u + 0x2000u * (i))
#define PP_STATUS     0x1008u
#define PP_CTRL       0x100cu
#define PP_RAW        0x1020u
#define PP_CLEAR      0x1024u
#define PP_MASK       0x1028u
#define PP_LIMIT      0x1088u
#define PP_ERRORS     0x0f18u       /* hang, bus error, bad tile list and similar */
#define M_GPMMU       0x3000u
#define GP_CMD        0x20u
#define GP_RAW        0x24u
#define GP_CLEAR      0x28u
#define GP_MASK       0x2cu
#define GP_ERRORS     0x706e44u     /* out of memory, hang, bus error, bad command and similar */

#define gpu_io_map ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
#define gpu_tc_alloc ((void *(*)(void (*)(void *, void *), void *))0x800456e9)
#define gpu_tc_enter ((int (*)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, \
                               uint32_t, uint32_t, uint32_t))0x800465e9)
#define gpu_deadline ((void (*)(uint32_t, uint32_t, uint64_t *))0x8001edbd)
#define commpage_ptr (*(uint8_t *volatile *)0x80457114)

extern uintptr_t gpt0;
static void *gpu_tc;

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v)
{
    *(volatile uint32_t *)a = v;
    __asm__ volatile("dsb" ::: "memory");
}

extern void j3_status_line(const char *s);
extern uint32_t j3_mali_publish(void);      /* mali.c */
static char *put_hex(char *p, uint32_t v, int digits)
{
    while (digits--)
        *p++ = "0123456789abcdef"[v >> (4 * digits) & 15u];
    *p++ = ' ';
    return p;
}

/* Shown and stored before the step is tried, so that a freeze names the step. */
static void gpu_mark(volatile struct gpu_share *g, uint32_t step)
{
    char b[16], *p = b;
    g->step = step;
    *p++ = 'G'; *p++ = 'P'; *p++ = 'U'; *p++ = ' ';
    p = put_hex(p, step, 2);
    *p = 0;
    j3_status_line(b);
    __asm__ volatile("dsb" ::: "memory");
}

/* Up to about 10 ms, or 1 ms with want_wait = 33 ticks. */
static int gpu_wait(uintptr_t a, uint32_t mask, uint32_t want, uint32_t limit)
{
    uint32_t t0 = ~rd(gpt0 + 0x30u), late;
    do {
        late = ~rd(gpt0 + 0x30u) - t0 >= limit;
        if ((rd(a) & mask) == want)
            return 0;
    } while (!late);
    return -1;
}

static void gpu_pause(uint32_t t)
{
    uint32_t t0 = ~rd(gpt0 + 0x30u);
    while (~rd(gpt0 + 0x30u) - t0 < t)
        ;
}

static uint32_t gpu_contact(volatile struct gpu_share *g)
{
    uintptr_t pmu = gpu_io_map(PMU_APB_PA, 0x4000u), aon = gpu_io_map(AON_APB_PA, 0x3000u);
    uintptr_t apb = gpu_io_map(GPU_APB_PA, 0x1000u), gpu = gpu_io_map(GPU_PA, 0x10000u);
    uint32_t off, i, ver[MALI_PP_COUNT];
    if (!pmu || !aon || !apb || !gpu)
        return 1;
    gpu_mark(g, 1);                                    /* power; these two blocks are always on */
    wr(pmu + REG_SET + PMU_SOFT_RST, 1u << 4);
    wr(pmu + REG_CLR + PMU_GPU_CFG, 1u << 25);
    if (gpu_wait(pmu + PMU_STATUS0, 0xfu << 24, 0, 328u))
        return 2;
    gpu_pause(33u);
    wr(aon + REG_SET, AON_EB0_GPU);
    if (!(rd(aon) & AON_EB0_GPU))
        return 3;
    wr(pmu + REG_CLR + PMU_SOFT_RST, 1u << 4);
    gpu_pause(33u);
    g->pwr = rd(pmu + PMU_STATUS0);
    if ((g->pwr >> 24 & 0xfu) || (rd(pmu + PMU_SOFT_RST) & (1u << 4)))
        return 4;
    gpu_mark(g, 2);                                    /* first access inside the graphics block */
    wr(apb + 4u, (rd(apb + 4u) & ~0x37u) | CLK_START);
    g->clk = rd(apb + 4u);
    gpu_pause(33u);
    gpu_mark(g, 3);                                    /* switch on the geometry and pixel parts */
    wr(gpu + M_PMU_MASK, 0);
    wr(gpu + M_PMU_DELAY, 0xffffu);
    off = rd(gpu + M_PMU_STATUS);
    g->pmu = off;
    if (off) {
        wr(gpu + M_PMU_CLEAR, 1u);
        wr(gpu + M_PMU_UP, off);
        if (gpu_wait(gpu + M_PMU_RAW, 1u, 1u, 328u))
            return 5;
        wr(gpu + M_PMU_CLEAR, 1u);
    }
    gpu_mark(g, 4);
    g->l2_size = rd(gpu + M_L2_SIZE);
    g->gp_ver = rd(gpu + M_GP_VERSION);
    for (i = 0; i < MALI_PP_COUNT; i++)
        g->pp_ver[i] = ver[i] = rd(gpu + M_PP_VERSION(i));
    gpu_mark(g, 5);
    i = j3_gpu_id_check(g->gp_ver, ver);
    return i ? 0x10u | i << 8 : 0;
}

#if J3_GPU_TEST >= 2
#include "gpu_job.h"
#if J3_GPU_TEST >= 3
#include "gpu_tri.h"
#endif

/* Results: 0x20 L2, 0x30 page tables, 0x40 reset, 0x50 no finish, 0x60 the chip reported an error,
 * 0x70 wrong pixel, 0x80 wrote outside its picture; + the pixel processor. */
static uint32_t gpu_draw(volatile struct gpu_share *g)
{
    static const uint32_t colour[MALI_PP_COUNT] = { 0xff332211u, 0xff6655c4u };
    volatile uint32_t *mem = (volatile uint32_t *)GJ_BASE;  /* mapped uncached at entry */
    uintptr_t gpu = gpu_io_map(GPU_PA, 0x10000u);
    uint32_t f[GJ_FRAME], wb[GJ_WB], i, j, t0, raw, bad;
    if (!gpu)
        return 1;
    gpu_mark(g, 6);
    gj_build(mem);
#if J3_GPU_TEST >= 3
    gt_build(mem);
#endif
    for (i = 0; i < MALI_PP_COUNT; i++)
        gj_paint(mem, i);
    wr(gpu + M_L2_COMMAND, 1u);
    if (gpu_wait(gpu + M_L2_STATUS, 1u, 0, 328u))
        return 0x20u;
    wr(gpu + M_L2_ENABLE, 3u);
    wr(gpu + M_L2_READS, 0x1cu);
    for (i = 0; i < MALI_PP_COUNT; i++) {
        uintptr_t mmu = gpu + M_PPMMU(i), pp = gpu + M_PP(i);
        gpu_mark(g, 7u + 2u * i);
        wr(pp + PP_MASK, 0);                            /* polled, no interrupts */
        wr(pp + PP_LIMIT, 0xc0ffe000u);
        wr(pp + PP_CTRL, 1u);                           /* stop its bus, then reset */
        if (gpu_wait(pp + PP_STATUS, 1u << 4, 1u << 4, 328u))
            return 0x40u + i;
        wr(pp + PP_CTRL, 1u << 5);
        t0 = ~rd(gpt0 + 0x30u);
        do {                                            /* reads back only after the reset */
            wr(pp + PP_LIMIT, 0xc01a0000u);
            if (~rd(gpt0 + 0x30u) - t0 > 328u)
                return 0x40u + i;
        } while (rd(pp + PP_LIMIT) != 0xc01a0000u);
        wr(pp + PP_LIMIT, 0);
        wr(mmu + 8u, 6u);
        if (gpu_wait(mmu, ~0u, 0, 328u))
            return 0x30u + i;
        wr(mmu + 0x1cu, 0);
        wr(mmu, GJ_BASE + GJ_DTE);
        wr(mmu + 8u, 4u);
        wr(mmu + 8u, 0);
        if (gpu_wait(mmu + 4u, 1u, 1u, 328u))
            return 0x30u + i;
        gpu_mark(g, g->step + 1u);
        gj_frame(f, wb, i, colour[i]);
        for (j = 0; j < GJ_FRAME; j++)
            wr(pp + 4u * j, f[j]);
        for (j = 0; j < GJ_WB; j++)
            wr(pp + 0x100u + 4u * j, wb[j]);
        wr(pp + 0x200u, 0);                             /* the other two outputs stay off */
        wr(pp + 0x300u, 0);
        wr(pp + PP_CLEAR, 0x1fffu);
        wr(pp + PP_CTRL, 1u << 6);
        t0 = ~rd(gpt0 + 0x30u);
        do
            raw = rd(pp + PP_RAW);
        while (!(raw & (PP_ERRORS | 1u)) && ~rd(gpt0 + 0x30u) - t0 < 3277u);
        g->raw |= (raw & 0xffffu) << (16u * i);
        if (raw & PP_ERRORS)
            return 0x60u + i;
        if (!(raw & 1u))
            return 0x50u + i;
        wr(pp + PP_CLEAR, 0x1fffu);
        __asm__ volatile("dsb" ::: "memory");
        g->pixel = mem[GJ_OUT(i) / 4u];
        bad = gj_check(mem, i, gj_pixel(colour[i]));
        if (bad)
            return 0x60u + 0x10u * bad + i;
    }
    gpu_mark(g, 11);
    return 0;
}

#if J3_GPU_TEST >= 3
/* Results: 0x90 geometry reset, 0x91 its page tables, 0x92 no finish, 0x93 it reported an error (raw = its
 * status), 0x94 L2; 0xa0 pixel processor no finish, 0xb0 error, + its number; 0xc1 wrong pixel (raw = place,
 * pixel = value), 0xc2 wrote outside. */
static uint32_t gpu_triangle(volatile struct gpu_share *g)
{
    volatile uint32_t *mem = (volatile uint32_t *)GJ_BASE;
    volatile uint32_t *fb = (volatile uint32_t *)0x9eb74000u;   /* the screen */
    uintptr_t gpu = gpu_io_map(GPU_PA, 0x10000u), mmu = gpu + M_GPMMU;
    uint32_t f[GJ_FRAME], wb[GJ_WB], r[6], i, j, t0, raw, at = 0, bad;
    if (!gpu)
        return 1;
    g->raw = g->pixel = 0;
    gj_paint(mem, 0);
    wr(gpu + M_L2_COMMAND, 1u);
    if (gpu_wait(gpu + M_L2_STATUS, 1u, 0, 328u))
        return 0x94u;
    wr(gpu + GP_MASK, 0);                               /* polled, no interrupts */
    wr(gpu + GP_CLEAR, 1u << 19);
    wr(gpu + GP_CMD, 1u << 10);                         /* reset */
    if (gpu_wait(gpu + GP_RAW, 1u << 19, 1u << 19, 328u))
        return 0x90u;
    wr(gpu + GP_CLEAR, 0x7fffffu);
    wr(mmu + 8u, 6u);
    if (gpu_wait(mmu, ~0u, 0, 328u))
        return 0x91u;
    wr(mmu + 0x1cu, 0);
    wr(mmu, GJ_BASE + GJ_DTE);
    wr(mmu + 8u, 4u);
    wr(mmu + 8u, 0);
    if (gpu_wait(mmu + 4u, 1u, 1u, 328u))
        return 0x91u;
    gpu_mark(g, 12);                                    /* corners, then which tiles they touch */
    gt_gp(r);
    for (i = 0; i < 6u; i++)
        wr(gpu + 4u * i, r[i]);
    wr(gpu + GP_CMD, 1u << 4);
    wr(gpu + GP_CMD, 3u);
    t0 = ~rd(gpt0 + 0x30u);
    do
        raw = rd(gpu + GP_RAW);
    while (!(raw & GP_ERRORS) && (raw & 3u) != 3u && ~rd(gpt0 + 0x30u) - t0 < 3277u);
    g->raw = raw;
    if (raw & GP_ERRORS)
        return 0x93u;
    if ((raw & 3u) != 3u)
        return 0x92u;
    wr(gpu + GP_CLEAR, 0x7fffffu);
    gpu_mark(g, 13);                                    /* both pixel processors, half the tiles each */
    wr(gpu + M_L2_COMMAND, 1u);
    if (gpu_wait(gpu + M_L2_STATUS, 1u, 0, 328u))
        return 0x94u;
    gj_frame(f, wb, 0, GT_BACK);
    for (i = 0; i < MALI_PP_COUNT; i++) {
        uintptr_t pp = gpu + M_PP(i);
        f[0] = GJ_BASE + GT_STREAM(i);
        for (j = 0; j < GJ_FRAME; j++)
            wr(pp + 4u * j, f[j]);
        for (j = 0; j < GJ_WB; j++)
            wr(pp + 0x100u + 4u * j, wb[j]);
        wr(pp + 0x200u, 0);
        wr(pp + 0x300u, 0);
        wr(pp + PP_CLEAR, 0x1fffu);
        wr(pp + PP_CTRL, 1u << 6);
    }
    for (i = 0; i < MALI_PP_COUNT; i++) {
        uintptr_t pp = gpu + M_PP(i);
        t0 = ~rd(gpt0 + 0x30u);
        do
            raw = rd(pp + PP_RAW);
        while (!(raw & (PP_ERRORS | 1u)) && ~rd(gpt0 + 0x30u) - t0 < 3277u);
        g->raw = raw;
        if (raw & PP_ERRORS)
            return 0xb0u + i;
        if (!(raw & 1u))
            return 0xa0u + i;
        wr(pp + PP_CLEAR, 0x1fffu);
    }
    __asm__ volatile("dsb" ::: "memory");
    gpu_mark(g, 14);
    /* Show it, right or wrong: middle of the screen, just above the text line, top row last. */
    j3_gpu_line = 1112u;
    gpu_pause(3277u);                                   /* a frame being copied finishes first */
    for (i = 0; i < GJ_H; i++)
        for (j = 0; j < GJ_W; j++)
            fb[(1114u + i) * 720u + 296u + j] = mem[GJ_OUT(0) / 4u + (GJ_H - 1u - i) * GJ_W + j];
    bad = gt_check(mem, &at);
    g->pixel = mem[GJ_OUT(0) / 4u + (bad == 1u ? (at >> 16) * GJ_W + (at & 0xffffu) : 47u * GJ_W + 64u)];
    if (bad) {
        g->raw = at;
        return 0xc0u + bad;
    }
    return 0;
}
#endif
#endif

static void gpu_after(uint32_t seconds)
{
    uint64_t dl = 0;
    gpu_deadline(seconds, 1000000000u, &dl);
    gpu_tc_enter(gpu_tc, 0u, 0u, 0u, (uint32_t)dl, (uint32_t)(dl >> 32), 0u, 0u, 1u);
}

static void gpu_step(void *p0, void *p1)
{
    uint8_t *cp = commpage_ptr;
    volatile struct gpu_share *g = (volatile struct gpu_share *)(cp + GPU_SHARE_OFF);
    static uint8_t ran;
#if J3_GL >= 2
    static uint32_t tries;
#endif
    char b[40], *p = b;
    (void)p0; (void)p1;
    if (ran) {                                      /* second call: give the line back */
        j3_gpu_line = 0;
        return;
    }
#if J3_GL >= 2
    /* Volume down held while starting: leave the chip alone, iOS then draws with the CPU as before.
     * The buttons are in the commpage (buttons.c). */
    if (!cp) {
        if (tries++ < 60u)
            gpu_after(1u);
        return;
    }
    ran = 1;
    g->magic = GPU_MAGIC;
    if (*(volatile uint32_t *)(cp + 0xfc0u) == 0x4a33424eu && (*(volatile uint32_t *)(cp + 0xfc4u) & 8u)) {
        g->err = 0xfffu;
        return;
    }
#endif
    ran = 1;
    if (!cp)
        return;
    j3_gpu_line = 1248u;
    gpu_pause(3277u);                               /* a frame being copied finishes first */
    g->magic = GPU_MAGIC;
    g->err = gpu_contact(g);
#if J3_GPU_TEST >= 2
    if (!g->err)
        g->err = gpu_draw(g);
#endif
#if J3_GPU_TEST >= 3
    if (!g->err)
        g->err = gpu_triangle(g);
#endif
#ifdef J3_GL
    if (!g->err)
        g->err = j3_mali_publish();     /* 0x3xx: the service did not start */
#endif
    *p++ = 'G'; *p++ = 'P'; *p++ = 'U'; *p++ = ' ';
    p = put_hex(p, g->step, 2);
    *p++ = g->err ? 'E' : 'O'; *p++ = g->err ? 'R' : 'K'; *p++ = ' ';
    p = put_hex(p, g->err, 4);
    p = put_hex(p, g->raw, 8);
    p = put_hex(p, g->pixel, 8);
    *p = 0;
    j3_status_line(b);
#if J3_GL >= 2
    j3_gpu_line = 0;                    /* the whole screen belongs to iOS */
#elif defined(J3_GL)
    gpu_after(g->err ? 60u : 600u);     /* the test program normally gives the line back itself */
#else
    gpu_after(60u);
#endif
}

/* One attempt, three minutes after the display starts, when the home screen is up. */
void j3_gpu_start(void)
{
    if (gpu_tc || !(gpu_tc = gpu_tc_alloc(gpu_step, 0)))
        return;
#if J3_GL >= 2
    gpu_after(4u);                      /* backboardd asks for the chip much later */
#else
    gpu_after(180u);
#endif
}
#endif
#endif
