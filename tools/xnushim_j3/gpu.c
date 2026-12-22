/*
 * Mali-400 MP2: power-up and identification only.  Draws nothing.
 *
 * Off by default: build with J3_GPU_TEST=1.  Touching a graphics block that has no power or clock
 * can stop the whole bus, so every step is checked before the next one, but this has never run on
 * the phone.
 *
 * Power, reset and clock follow the GPL Samsung kernel for this phone (chip_x35l register headers,
 * scx35l-sp9830ied-clocks.dtsi).  Block layout and power-up of the Mali parts follow Linux lima and
 * gpu/mali400/mali400.c in square3ang/m0xnu.
 */
#include <stdint.h>

#define MALI_PP_COUNT 2u

/* What was read, and whether it is the chip we expect. */
struct gpu_share { uint32_t magic, step, err, pwr, pmu, gp_ver, pp_ver[MALI_PP_COUNT], l2_size, clk; };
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
#define CLK_153M6     0u            /* slowest choice: needs no extra voltage */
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
    g->step = 1;                                    /* power; these two blocks are always on */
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
    g->step = 2;                                    /* first access inside the graphics block */
    wr(apb + 4u, (rd(apb + 4u) & ~0x37u) | CLK_153M6);
    g->clk = rd(apb + 4u);
    gpu_pause(33u);
    g->step = 3;                                    /* switch on the geometry and pixel parts */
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
    g->step = 4;
    g->l2_size = rd(gpu + M_L2_SIZE);
    g->gp_ver = rd(gpu + M_GP_VERSION);
    for (i = 0; i < MALI_PP_COUNT; i++)
        g->pp_ver[i] = ver[i] = rd(gpu + M_PP_VERSION(i));
    g->step = 5;
    i = j3_gpu_id_check(g->gp_ver, ver);
    return i ? 0x10u | i << 8 : 0;
}

static void gpu_step(void *p0, void *p1)
{
    uint8_t *cp = commpage_ptr;
    volatile struct gpu_share *g = (volatile struct gpu_share *)(cp + GPU_SHARE_OFF);
    (void)p0; (void)p1;
    if (!cp)
        return;
    g->magic = GPU_MAGIC;
    g->err = gpu_contact(g);
}

/* One attempt, a minute after the display starts. */
void j3_gpu_start(void)
{
    uint64_t dl = 0;
    if (gpu_tc || !(gpu_tc = gpu_tc_alloc(gpu_step, 0)))
        return;
    gpu_deadline(60u, 1000000000u, &dl);
    gpu_tc_enter(gpu_tc, 0u, 0u, 0u, (uint32_t)dl, (uint32_t)(dl >> 32), 0u, 0u, 1u);
}
#endif
#endif
