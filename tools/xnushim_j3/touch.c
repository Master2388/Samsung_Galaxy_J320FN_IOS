/*
 * IST3038C touchscreen on SPRD I2C1 (0x70600000, address 0x50), polled.
 *
 * Register use and message format follow the GPL Samsung kernel for this phone:
 * drivers/i2c/busses/i2c-sprd.c, drivers/input/touchscreen/ist30xxc/, drivers/platform/sprd/adi.c
 * and drivers/regulator/sc2723-regulator_dt.c.
 *
 * A thread call powers the chip (vddsim2, 3.0 V, used by nothing else on this phone), starts its
 * scan and polls it.  Results go to a spare part of the commpage, which every iOS process can
 * read.  Every wait is bounded, and three failed attempts switch the driver off.
 */
#include <stdint.h>

#define TP_MAX 10u
struct j3_touch { uint8_t id, down; uint16_t x, y; };

#define IST_ADDR       0x50u
#define IST_INTR_MSG   0xb00b0104u /* (0x800b << 16) | 0x30000100 | 0x04 */
#define IST_COORD      0xb00b0108u
#define IST_CMD        0xb00b013cu
#define IST_CHIPID     0xc0001000u /* direct access, only while held */
#define IST_START      0x00010001u
#define IST_HOLD       0x00020000u
#define IST_BURST      (1u << 27)
#define IST_INTR_STATUS 0x00000c00u /* both bits set in a touch report */

/* Decode the interrupt message plus one word per finger.  Returns the finger count, or -1 if
 * the message is not a touch report (0, all ones, chip exception, calibration, bad count). */
int j3_touch_decode(const uint32_t *msg, struct j3_touch *out)
{
    uint32_t m = msg[0], n = (m >> 12) & 0xfu, i;
    if (m == 0u || m == 0xffffffffu || (m & 0xffffff00u) == 0xe11ce900u)
        return -1;
    if ((m & IST_INTR_STATUS) != IST_INTR_STATUS || n > TP_MAX)
        return -1;
    for (i = 0; i < n; i++) {
        uint32_t f = msg[1 + i];
        out[i].y = (uint16_t)(f & 0xfffu);          /* bits 11:0 */
        out[i].x = (uint16_t)((f >> 12) & 0xfffu);  /* bits 23:12; 27:24 is the area */
        out[i].id = (uint8_t)(f >> 28);             /* 1..10 */
        out[i].down = (uint8_t)(out[i].id && ((m >> (out[i].id - 1u)) & 1u));
        if (out[i].id == 0u || out[i].id > TP_MAX || out[i].x >= 720u || out[i].y >= 1280u)
            return -1;
    }
    return (int)n;
}

/* Shared with user space at commpage + 0xe00; keep in step with tools/iosbin/j3probe.c.
 * seq is odd while the kernel is writing. */
#define TP_SHARE_OFF   0xe00u
#define TP_MAGIC       0x4a335450u /* J3TP */
#define TP_RING        16u
struct tp_share {
    uint32_t magic, seq, state, err;
    uint32_t pd0, vol0, pd1, vol1;     /* PMIC registers before and after */
    uint32_t i2c_ctl, chipid, last_msg, polls;
    uint32_t bad, reports, count, cpu_khz;
    struct j3_touch t[TP_MAX];         /* current fingers */
    struct { uint32_t ms, msg, f0, n; } ring[TP_RING]; /* last changed reports */
};
_Static_assert(sizeof(struct tp_share) <= 0x200u, "commpage space");

#ifndef J3_HOST_TEST
#define I2C1_PA      0x70600000u
#define AP_APB_PA    0x71300000u
#define ADI_PA       0x40030000u    /* controller; PMIC registers start 0x8000 above */
#define I2C1_EB      (1u << 9)      /* in AP_APB_EB, offset 0 */
#define AP_APB_SET   0x1000u        /* write-one-to-set alias */
#define I2C_CTL      0x00u
#define I2C_CMD      0x04u
#define I2C_CLKD0    0x08u
#define I2C_CLKD1    0x0cu
#define I2C_DVD      0x1cu
#define CTL_INT      (1u << 0)
#define CTL_IE       (1u << 3)      /* the status bit is only raised with this set */
#define CTL_EN       (1u << 4)
#define CMD_INT_ACK  (1u << 0)
#define CMD_TX_ACK   (1u << 1)      /* set = NAK, on the last byte read */
#define CMD_WRITE    (1u << 2)
#define CMD_READ     (1u << 3)
#define CMD_STOP     (1u << 4)
#define CMD_START    (1u << 5)
#define CMD_ACK      (1u << 6)      /* set = no acknowledge received */
#define CMD_BUSY     (1u << 7)

#define PMIC_LDO_PD   0x814u        /* offset from ADISLAVE */
#define PMIC_LDO_V5   0x82cu
#define SIM2_PD       (1u << 3)
#define SIM2_3V0      (180u << 8)   /* 1.2 V + 180 * 10 mV, in bits 15:8; 7:0 is another supply */

typedef uintptr_t (*tp_io_map_t)(uintptr_t, uint32_t);
#define tp_io_map ((tp_io_map_t)0x800c0bf5) /* ml_io_map, Thumb */
#define tp_tc_alloc ((void *(*)(void (*)(void *, void *), void *))0x800456e9)
#define tp_tc_enter ((int (*)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, \
                              uint32_t, uint32_t, uint32_t))0x800465e9)
#define tp_deadline ((void (*)(uint32_t, uint32_t, uint64_t *))0x8001edbd)
#define commpage_ptr (*(uint8_t *volatile *)0x80457114)

extern uintptr_t gpt0, syscnt;
extern void j3_buttons_start(void);
extern void j3_battery_start(void);
extern void j3_motor_start(void);
extern void j3_motor_stop(void);
static uintptr_t i2c, adi;
static void *tp_tc;
static struct tp_share *sh;
static uint32_t tp_state, tp_fails;

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static inline uint32_t ticks(void) { return ~rd(gpt0 + 0x30u); } /* 32.768 kHz, counts down */
static inline void dmb(void) { __asm__ volatile("dmb" ::: "memory"); }

/* ---- PMIC over ADI.  The watchdog feed uses the same bus from the timer FIQ, so FIQ and IRQ
 * are off and the bus is locked for each access (a few microseconds). ---- */
extern uint32_t j3_adi_lock(void);
extern void j3_adi_unlock(uint32_t f);

int j3_pmic_map(void)
{
    if (!adi)
        adi = tp_io_map(ADI_PA, 0x9000u);
    return adi ? 0 : -1;
}

int j3_pmic_read(uint32_t off, uint32_t *out)
{
    uint32_t cfg = rd(adi + 0x1cu), v = 0, i, f;
    int bits = (int)(cfg & 0x3fu) - (int)((cfg >> 11) & 0x1fu) + 1;
    uint32_t mask, want = ADI_PA + 0x8000u + off;
    if (bits < 8 || bits > 15)
        return -1;
    mask = (1u << bits) - 1u;
    f = j3_adi_lock();
    wr(adi + 0x24u, want);
    for (i = 0; i < 2000u; i++) {
        v = rd(adi + 0x28u);
        if (!(v & 0x80000000u))
            break;
    }
    j3_adi_unlock(f);
    /* the reply carries the register address; do not trust a value without it */
    if ((v & 0x80000000u) || ((v >> 16) & mask) != (want & mask))
        return -1;
    *out = v & 0xffffu;
    return 0;
}

int j3_pmic_write(uint32_t off, uint32_t v)
{
    uint32_t i, ok = 0, got = 0, f = j3_adi_lock();
    for (i = 0; i < 2000u && !ok; i++)
        ok = rd(adi + 0x2cu) & (1u << 10);  /* write queue empty */
    if (ok) {
        wr(adi + 0x8000u + off, v);
        for (i = 0, ok = 0; i < 2000u && !ok; i++)
            ok = rd(adi + 0x2cu) & (1u << 10);
    }
    j3_adi_unlock(f);
    return ok && !j3_pmic_read(off, &got) && got == v ? 0 : -1;
}

#define OFF_READ  j3_pmic_read
#define OFF_WRITE j3_pmic_write
#include "pwroff.h"
/* comes back only if it did not work */
void j3_power_off(void)
{
    if (adi) {
        j3_motor_stop();
        (void)power_off_steps();
    }
}

/* 3.0 V first, then on; only the vddsim2 bits change. */
static int tp_power(void)
{
    uint32_t pd, vol, want;
    if (j3_pmic_read(PMIC_LDO_PD, &pd) || j3_pmic_read(PMIC_LDO_V5, &vol))
        return -1;
    if (!sh->pd0 && !sh->vol0) {
        sh->pd0 = pd | 0x10000u;
        sh->vol0 = vol | 0x10000u;
    }
    want = (vol & 0xffu) | SIM2_3V0;
    if (vol != want && j3_pmic_write(PMIC_LDO_V5, want))
        return -1;
    if ((pd & SIM2_PD) && j3_pmic_write(PMIC_LDO_PD, pd & ~SIM2_PD))
        return -1;
    if (j3_pmic_read(PMIC_LDO_PD, &sh->pd1) || j3_pmic_read(PMIC_LDO_V5, &sh->vol1))
        return -1;
    return 0;
}

/* ---- I2C ---- */
/* Wait up to about 5 ms for (reg & mask) to become set or clear.  The last look comes after the
 * time check, so being preempted here does not count as a timeout. */
static int tp_wait(uint32_t reg, uint32_t mask, int set)
{
    uint32_t t0 = ticks(), late;
    do {
        late = ticks() - t0 >= 165u;
        if (!!(rd(i2c + reg) & mask) == set)
            return 0;
    } while (!late);
    return -1;
}

static int tp_cmd(uint32_t cmd)
{
    wr(i2c + I2C_CMD, cmd);
    if (tp_wait(I2C_CTL, CTL_INT, 1) || tp_wait(I2C_CMD, CMD_BUSY, 0))
        return -1;
    wr(i2c + I2C_CMD, (rd(i2c + I2C_CMD) & 0xff00u) | CMD_INT_ACK);
    return 0;
}

static int tp_put(uint32_t byte, uint32_t flags)
{
    return tp_cmd(byte << 8 | CMD_WRITE | flags) || tp_wait(I2C_CMD, CMD_ACK, 0) ? -1 : 0;
}

static int tp_addr(uint32_t reg)
{
    int i;
    wr(i2c + I2C_CTL, rd(i2c + I2C_CTL) | CTL_EN | CTL_IE);
    if (tp_put(IST_ADDR << 1, CMD_START))
        return -1;
    for (i = 24; i >= 0; i -= 8)
        if (tp_put((reg >> i) & 0xffu, 0))
            return -1;
    return 0;
}

static int tp_fail(void)
{
    wr(i2c + I2C_CMD, CMD_STOP);
    return -1;
}

/* Read n big-endian words from a 32-bit chip address. */
static int tp_read(uint32_t reg, uint32_t *out, uint32_t n)
{
    uint32_t i, k;
    if (tp_addr(reg) || tp_put(IST_ADDR << 1 | 1u, CMD_START))
        return tp_fail();
    for (i = 0; i < n; i++) {
        uint32_t w = 0;
        for (k = 0; k < 4u; k++) {
            int last = i == n - 1u && k == 3u;
            if (tp_cmd(CMD_READ | (last ? CMD_STOP | CMD_TX_ACK : 0u)))
                return tp_fail();
            w = w << 8 | ((rd(i2c + I2C_CMD) >> 8) & 0xffu);
        }
        out[i] = w;
    }
    return 0;
}

static int tp_write(uint32_t reg, uint32_t v)
{
    int i;
    if (tp_addr(reg))
        return tp_fail();
    for (i = 24; i >= 0; i -= 8)
        if (tp_put((v >> i) & 0xffu, i ? 0 : CMD_STOP))
            return tp_fail();
    return 0;
}

static void tp_bus_init(uintptr_t apb)
{
    wr(apb + AP_APB_SET, I2C1_EB);
    __asm__ volatile("dsb" ::: "memory");
    wr(i2c + I2C_CTL, rd(i2c + I2C_CTL) & ~(CTL_EN | CTL_IE));
    wr(i2c + I2C_CLKD0, 64u);       /* 26 MHz / (4 * 100 kHz) - 1 */
    if (rd(i2c + I2C_CTL) >> 24 >= 7u)
        wr(i2c + I2C_DVD, 0x75u);
    wr(i2c + I2C_CLKD1, 0);
    wr(i2c + I2C_CTL, rd(i2c + I2C_CTL) | CTL_EN | CTL_IE);
    wr(i2c + I2C_CMD, CMD_INT_ACK);
}

/* CPU clock in kHz: cycle counter against the 32.768 kHz timer for about 10 ms.  Measures only;
 * the counter's settings are put back.  Being preempted does not matter, both keep counting. */
static uint32_t cpu_khz(void)
{
    uint32_t cr, en, c0, c1, t0, t;
    __asm__ volatile("mrc p15, 0, %0, c9, c12, 0" : "=r"(cr));
    __asm__ volatile("mrc p15, 0, %0, c9, c12, 1" : "=r"(en));
    __asm__ volatile("mcr p15, 0, %0, c9, c12, 0" :: "r"((cr & ~0xeu) | 1u)); /* on, no /64, no reset */
    __asm__ volatile("mcr p15, 0, %0, c9, c12, 1\nisb" :: "r"(1u << 31));
    t0 = ticks();
    __asm__ volatile("mrc p15, 0, %0, c9, c13, 0" : "=r"(c0));
    while ((t = ticks() - t0) < 328u)
        ;
    __asm__ volatile("mrc p15, 0, %0, c9, c13, 0" : "=r"(c1));
    if (!(en & (1u << 31)))
        __asm__ volatile("mcr p15, 0, %0, c9, c12, 2" :: "r"(1u << 31));
    __asm__ volatile("mcr p15, 0, %0, c9, c12, 0\nisb" :: "r"(cr & ~6u));
    return (c1 - c0) / t * 4096u / 125u; /* * 32768 / 1000 */
}

/* ---- polling ---- */
static void tp_poll(void)
{
    uint32_t msg[1 + TP_MAX], n, i;
    struct j3_touch t[TP_MAX];
    int c;
    if (sh->polls++ % 600u == 0u)
        sh->cpu_khz = cpu_khz();
    if (tp_read(IST_INTR_MSG, msg, 1)) {
        sh->bad++;
        return;
    }
    n = (msg[0] >> 12) & 0xfu;
    if ((msg[0] & IST_INTR_STATUS) != IST_INTR_STATUS || n > TP_MAX)
        n = 0;
    if (n && tp_read(IST_COORD | IST_BURST, msg + 1, n)) {
        sh->bad++;
        return;
    }
    c = j3_touch_decode(msg, t);
    if (msg[0] == sh->last_msg && !n)
        return;
    sh->seq++;
    dmb();
    sh->last_msg = msg[0];
    i = sh->reports % TP_RING;
    sh->ring[i].ms = rd(syscnt + 0x0cu);
    sh->ring[i].msg = msg[0];
    sh->ring[i].f0 = n ? msg[1] : 0;
    sh->ring[i].n = (uint32_t)c;
    sh->reports++;
    sh->count = c > 0 ? (uint32_t)c : 0;
    for (i = 0; i < sh->count; i++)
        sh->t[i] = t[i];
    dmb();
    sh->seq++;
}

static void tp_again(uint32_t ms)
{
    uint64_t dl = 0;
    tp_deadline(ms, 1000000u, &dl);
    tp_tc_enter(tp_tc, 0u, 0u, 0u, (uint32_t)dl, (uint32_t)(dl >> 32), 0u, 0u, 1u);
}

/* Milliseconds to the next poll.  A read keeps the CPU busy for 1 ms (2.5 ms with a finger down)
 * at 100 kHz, so read fast only while touched and for a short time after. */
static uint32_t tp_interval(void)
{
    static uint32_t since; /* polls since a finger was last down */
    since = sh->count ? 0 : since + 1u;
    return since < 60u ? 12u : 30u;
}

/* state: 1 power, 2 bus and start, 3 polling, 0xff off.  err names the step that failed last. */
static void tp_step(void *p0, void *p1)
{
    uint32_t err = 0, next = 100u;
    (void)p0; (void)p1;
    if (!sh) {
        uint8_t *cp = commpage_ptr;
        if (!cp) {
            tp_again(1000u);
            return;
        }
        sh = (struct tp_share *)(cp + TP_SHARE_OFF);
        sh->cpu_khz = cpu_khz();
        sh->magic = TP_MAGIC;
        tp_state = 1;
    }
    if (tp_state == 1u) {
        if (!adi)
            adi = tp_io_map(ADI_PA, 0x9000u);
        if (adi) {
            j3_buttons_start();
            j3_battery_start();
            j3_motor_start();
        }
        err = !adi ? 1u : tp_power() ? 2u : 0u;
        next = 300u;                /* the chip loads its firmware after power-on */
    } else if (tp_state == 2u) {
        uintptr_t apb = tp_io_map(AP_APB_PA, 0x2000u);
        if (!i2c)
            i2c = tp_io_map(I2C1_PA, 0x1000u);
        if (!apb || !i2c) {
            err = 3u;
        } else {
            tp_bus_init(apb);
            sh->i2c_ctl = rd(i2c + I2C_CTL);
            if (tp_write(IST_CMD, IST_HOLD | 1u))
                err = 4u;
            else if (tp_read(IST_CHIPID, &sh->chipid, 1))
                err = 5u;
            if (!err && tp_write(IST_CMD, IST_HOLD))
                err = 6u;
            if (!err && tp_write(IST_CMD, IST_START))
                err = 7u;
        }
    } else if (tp_state == 3u) {
        tp_poll();
        next = tp_interval();
    }
    if (err) {
        sh->err = err | ++tp_fails << 8;
        tp_state = tp_fails < 3u ? 1u : 0xffu;
        next = 1000u;
    } else if (tp_state < 3u) {
        tp_state++;
    }
    sh->state = tp_state;
    if (tp_state != 0xffu)
        tp_again(next);
}

/* Called once from the display start, in thread context. */
void j3_touch_start(void)
{
    if (tp_tc)
        return;
    tp_tc = tp_tc_alloc(tp_step, 0);
    if (tp_tc)
        tp_again(5000u);
}
#endif
