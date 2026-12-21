/*
 * Run 112 extended kernel/FIQ diagnostic block (linked into .drv, called via
 * exy_diag_fill_fn from strategy/panic snapshots and from the debug FIQ).
 */
#include <stdint.h>

#define FIQ_RING_BASE      0x9ff40000u
#define FIQ_RING_META      0x9ff41000u
#define FIQ_RING_SLOTS     64u
#define FIQ_RING_WORDS     16u

extern uintptr_t gicd, gicc, gpt0, syscnt;
extern volatile uint32_t exy_fiq_sample[8];
extern volatile uint32_t exy_fiq_dbg[24];
extern uint32_t exy_dbg[16];
extern volatile uint32_t exy_fb_ready;
extern volatile uint32_t exy_dbg_watch;
extern volatile uint32_t wdt_feeds;
extern void (*volatile exy_fb_debug_fn)(uint32_t *);
extern uintptr_t sh_base;

volatile uint32_t exy_diag_fast;
uint32_t exy_diag_buf[128] __attribute__((aligned(32)));
static uint32_t exy_diag_seq;

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }

void exy_diag_fill_drv(void)
{
    uint32_t fast = exy_diag_fast;
    for (uint32_t i = 0; i < 128u; i++)
        exy_diag_buf[i] = 0;
    exy_diag_buf[0] = 0x4a334447u; /* J3DG */
    exy_diag_buf[1] = ++exy_diag_seq;
    exy_diag_buf[2] = ~rd(gpt0 + 0x30u);
    for (uint32_t i = 0; i < 8u; i++)
        exy_diag_buf[3u + i] = exy_fiq_sample[i];
    if (!fast && exy_fb_debug_fn)
        exy_fb_debug_fn(&exy_diag_buf[11]);
    exy_diag_buf[27] = rd(0x9ff0000cu); /* RAM log write_pos */
    exy_diag_buf[28] = rd(0x9ff00010u); /* restarts */
    exy_diag_buf[29] = rd(0x9ff00014u); /* last_exc */
    exy_diag_buf[30] = exy_fb_ready;
    exy_diag_buf[31] = exy_dbg_watch;
    exy_diag_buf[32] = exy_dbg[15];
    for (uint32_t i = 0; i < 24u; i++)
        exy_diag_buf[33u + i] = exy_fiq_dbg[i];
    exy_diag_buf[46] = (uint32_t)gicd;
    exy_diag_buf[47] = (uint32_t)gicc;
    exy_diag_buf[48] = (uint32_t)gpt0;
    exy_diag_buf[49] = wdt_feeds;
    {
        uint32_t cpsr;
        __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
        exy_diag_buf[63] = cpsr;
    }

    volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
    uint32_t total = meta[1];
    exy_diag_buf[64] = 0x4a334432u; /* J3D2 */
    exy_diag_buf[65] = fast ? 1u : 2u;
    exy_diag_buf[66] = meta[3];
    exy_diag_buf[67] = meta[4];
    exy_diag_buf[68] = meta[5];
    exy_diag_buf[69] = total;
    exy_diag_buf[70] = meta[39]; /* max FIQ handler duration ms */
    exy_diag_buf[71] = meta[44] | (meta[45] << 16); /* handler >5ms / >50ms counts */
    exy_diag_buf[72] = meta[6];
    if (total) {
        uint32_t idx = (total - 1u) & (FIQ_RING_SLOTS - 1u);
        volatile uint32_t *r = (volatile uint32_t *)(uintptr_t)
            (FIQ_RING_BASE + idx * (FIQ_RING_WORDS * 4u));
        for (uint32_t i = 0; i < FIQ_RING_WORDS; i++)
            exy_diag_buf[73u + i] = r[i];
    }
    if (gicd && gicc && gpt0) {
        exy_diag_buf[89] = rd(gicd + 0x000u);
        exy_diag_buf[90] = rd(gicc + 0x000u);
        exy_diag_buf[91] = rd(gicc + 0x004u);
        exy_diag_buf[92] = rd(gicc + 0x018u);
        exy_diag_buf[93] = rd(gicd + 0x100u);
        exy_diag_buf[94] = rd(gicd + 0x104u);
        exy_diag_buf[95] = rd(gicd + 0x200u);
        exy_diag_buf[96] = rd(gicd + 0x204u);
        exy_diag_buf[97] = rd(gpt0 + 0x00u);
        exy_diag_buf[98] = rd(gpt0 + 0x08u);
        exy_diag_buf[99] = rd(gpt0 + 0x0cu);
        exy_diag_buf[100] = rd(gpt0 + 0x10u);
        exy_diag_buf[101] = rd(gpt0 + 0x30u);
    }
    {
        volatile uint32_t *sc = (volatile uint32_t *)(uintptr_t)syscnt;
        exy_diag_buf[102] = sc[1];
        exy_diag_buf[103] = sc[3];
        exy_diag_buf[104] = sc[2];
        exy_diag_buf[105] = sc[0];
    }
    exy_diag_buf[106] = wdt_feeds;
    exy_diag_buf[107] = exy_dbg[15];
    exy_diag_buf[108] = meta[7];
    exy_diag_buf[109] = meta[8];
    exy_diag_buf[110] = meta[9];
    exy_diag_buf[111] = meta[10];
    exy_diag_buf[112] = meta[41] | (meta[42] << 10) | (meta[43] << 20);
    exy_diag_buf[113] = meta[12];
    exy_diag_buf[114] = meta[13];
    exy_diag_buf[115] = meta[14];
    exy_diag_buf[116] = meta[15];
    exy_diag_buf[117] = meta[40]; /* max external gap overshoot ms */
    exy_diag_buf[118] = meta[16]; /* panic count */
    exy_diag_buf[119] = meta[17]; /* panic arg0 */
    exy_diag_buf[120] = meta[18]; /* panic caller LR */
    exy_diag_buf[121] = meta[19]; /* panic entry kind */
    exy_diag_buf[122] = meta[20]; /* busy_since SYSCNT ms */
    exy_diag_buf[123] = meta[21]; /* forced busy-stuck persists */
    exy_diag_buf[124] = meta[22]; /* forced busy flags */
    exy_diag_buf[125] = meta[23]; /* max busy ms observed */
    exy_diag_buf[126] = meta[24]; /* last high-rate header SYSCNT ms */
    exy_diag_buf[127] = meta[25]; /* high-rate header write count */
}
