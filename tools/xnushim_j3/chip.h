/* The graphics chip itself: its parts, clock and power (mali.c; tests/chip_test.c with a simulated chip).
 * Only the worker thread of mali.c calls these, between jobs.  The user provides rd, wr, ticks, iosleep, gpu and WORK_PA. */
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
#define MS(n)       ((n) * 32768u / 1000u + 1u)
#define GPU_APB_PA  0x60100000u
#define CLK_LOW     2u
#define CLK_HIGH    4u
#define CLK_WAIT    0u
extern volatile uint32_t j3_mali_stat[8], j3_mali_perf[10];
static uintptr_t apb, pmu;
static uint32_t clk_high, clk_t0;
static volatile uint32_t chip_off;      /* no power: nothing in the chip may be touched, or the phone hangs */

static void set_clock(uint32_t sel)
{
    uint32_t t0;
    if (chip_off)                       /* its clock register has no power either */
        return;
    wr(apb + 4u, (rd(apb + 4u) & ~0x37u) | sel);
    for (t0 = ticks(); ticks() - t0 < 5u;)      /* Samsung waits 100 us */
        ;
    j3_mali_perf[8] = rd(apb + 4u);
}
/* After each job: 256 MHz while starting, then 384; after a failed job 256 for good. */
static void clock_step(uint32_t failed)
{
    static uint32_t given_up;
    if (!apb || chip_off || given_up)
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

/* Power management unit, always on */
#define PMU_APB_PA   0x402b0000u
#define PMU_GPU_CFG  0x20u              /* bit 25: off */
#define PMU_SOFT_RST 0xb0u              /* bit 4: graphics */
#define PMU_STATUS0  0xbcu              /* 27:24: 0 = on */
#define PMU_SET      0x1000u
#define PMU_CLR      0x2000u
static uint32_t restarts;
volatile uint32_t j3_chip_log;          /* times switched off << 16 | failed wake-ups, up to 15 << 12 | longest wake-up, ms */

/* From any state to working, the way gpu.c does it at the start.  cut: take the power away first. */
static int chip_up(uint32_t cut)
{
    uint32_t off;
    chip_off = 1;
    wr(pmu + PMU_SET + PMU_SOFT_RST, 1u << 4);
    if (cut) {
        wr(pmu + PMU_SET + PMU_GPU_CFG, 1u << 25);
        iosleep(5);
    }
    wr(pmu + PMU_CLR + PMU_GPU_CFG, 1u << 25);
    iosleep(2);
    if (wait_reg(pmu + PMU_STATUS0, 0xfu << 24, 0, MS(20)))
        return -1;
    wr(pmu + PMU_CLR + PMU_SOFT_RST, 1u << 4);
    iosleep(2);
    chip_off = 0;
    set_clock(CLK_LOW);
    clk_high = 0;
    clk_t0 = ticks();
    wr(gpu + 0x200cu, 0);               /* the chip's own power switch, see gpu.c */
    wr(gpu + 0x201cu, 0xffffu);
    off = rd(gpu + 0x2008u);
    if (off) {
        wr(gpu + 0x2018u, 1u);
        wr(gpu + 0x2000u, off);
        if (wait_reg(gpu + 0x2010u, 1u, 1u, MS(20)))
            return -1;
        wr(gpu + 0x2018u, 1u);
    }
    return chip_on();
}

/* Run 208: a pixel core hung, did not take its own reset, and every picture after it failed.  So the whole chip: first its
 * reset line, then off and on. */
static int chip_restart(void)
{
    uint32_t way;
    int e = -1;
    if (!pmu || !apb)
        return -1;
    restarts++;
    for (way = 0; way < 2u && e; way++)
        e = chip_up(way);
    /* for the log: restarts 14:9, 15 = the last one did not help */
    j3_mali_stat[7] = (j3_mali_stat[7] & 0xffff01ffu) | (restarts & 63u) << 9 | (e ? 0x8000u : 0);
    stuck = e != 0;                     /* then again after the next job */
    return e;
}

/* Screen off for a while and nothing to draw (Run 222).  All that the chip knows is in memory and is told to it again. */
static void chip_sleep(void)
{
    if (chip_off || stuck || !pmu || !apb)
        return;
    chip_off = 1;
    j3_chip_log += 0x10000u;
    wr(pmu + PMU_SET + PMU_SOFT_RST, 1u << 4);
    wr(pmu + PMU_SET + PMU_GPU_CFG, 1u << 25);
}

/* Before a job.  0 = the chip works. */
static int chip_wake(void)
{
    uint32_t t = ticks(), n = j3_chip_log;
    int e;
    if (!chip_off)
        return 0;
    e = chip_up(0);
    if (e)
        e = chip_up(1);
    if (e && !chip_off) {               /* it has power but does not answer: treat it as off, so the next job tries again */
        wr(pmu + PMU_SET + PMU_SOFT_RST, 1u << 4);
        chip_off = 1;
    }
    stuck = 0;
    t = (ticks() - t) >> 5;             /* about ms */
    if (t > 0xfffu)
        t = 0xfffu;
    if (t > (n & 0xfffu))
        n = (n & ~0xfffu) | t;
    if (e && (n & 0xf000u) != 0xf000u)
        n += 0x1000u;
    j3_chip_log = n;
    return e;
}
