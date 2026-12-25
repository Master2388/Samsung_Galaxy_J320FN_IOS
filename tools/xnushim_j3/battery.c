/*
 * Battery gauge (SC2723 power chip) and charger (SM5701, I2C2 address 0x49): reading only.
 *
 * Only switches the gauge and its clock on, which are off after a restart (Run 153).  Writes nothing to
 * the charger, so charging stays exactly as the bootloader set it.  Not done yet, and needed before
 * anything here may control charging: battery temperature.
 *
 * Register use and battery data follow the GPL Samsung kernel for this phone:
 * drivers/battery/sprd_2713_fgu.c, sm5701_charger.c and sprd-scx35l_batterydata_j3xlte_r00.dtsi.
 * Off by default: build with J3_BATTERY=1.
 */
#include <stdint.h>

/* Gauge reading at 4.2 V.  Each phone has its own value in fuses; Samsung's kernel prints it at boot
 * ("fgu_nv_4200mv").  This is the test phone's.  Samsung's fallback for others is 2752. */
#ifndef J3_FGU_4200MV
#define J3_FGU_4200MV 2926
#endif
#define FGU_ZERO_CUR 8192               /* current reading at 0 mA */
#define BAT_RINT_MOHM 230               /* battery resistance at 25 C */

int32_t j3_bat_mv(uint32_t raw)
{
    return (int32_t)(raw * 4200u / J3_FGU_4200MV);
}

/* Positive while charging. */
int32_t j3_bat_ma(uint32_t raw)
{
    int32_t per_volt = (J3_FGU_4200MV * 10 + 21) / 42;
    int32_t per_amp = (per_volt * 4 * 199 + 100) / 200;     /* sense resistor 19.9 of 20 mOhm */
    return ((int32_t)raw - FGU_ZERO_CUR) * 1000 / per_amp;
}

/* Resting voltage to percent, 5 % a step from 100 down to 0. */
int32_t j3_bat_percent(int32_t mv, int32_t ma)
{
    static const uint16_t ocv[21] = {
        4285, 4247, 4192, 4139, 4088, 4044, 3994, 3959, 3923, 3873, 3838,
        3816, 3799, 3785, 3775, 3768, 3750, 3713, 3689, 3673, 3400 };
    int32_t v = mv - ma * BAT_RINT_MOHM / 1000, i;
    if (v >= ocv[0])
        return 100;
    for (i = 1; i < 21; i++)
        if (v > ocv[i])
            return 100 - 5 * i + (5 * (v - ocv[i]) + (ocv[i - 1] - ocv[i]) / 2) / (ocv[i - 1] - ocv[i]);
    return 0;
}

/* Level for the user, in millionths of a percent: start from the voltage, then count the charge going in
 * and out, and drift slowly (20 minutes) towards the voltage's opinion.  Never up while unplugged, never
 * 0, because iOS would shut down on a wrong reading. */
#define BAT_MAH 2600
#define ST_VBUS    0x000004u            /* charger status, registers 06-08 */
#define ST_TOPOFF  0x000100u
#define ST_DONE    0x000200u
#define ST_CHGON   0x000800u
struct bat_level { int32_t micro, shown, started; };
int32_t j3_bat_level(struct bat_level *l, int32_t mv, int32_t ma, uint32_t ms, uint32_t st)
{
    int32_t want = j3_bat_percent(mv, ma) * 1000000, p;
    int usb = !!(st & ST_VBUS);
    if (ms > 20000u)
        ms = 20000u;
    if (!l->started)
        l->micro = want;
    else
        l->micro += ma * (int32_t)ms / 36 * 10 / BAT_MAH * 100 + (want - l->micro) / 240;
    if ((usb && st & ST_DONE) || (usb && st & ST_TOPOFF && ma < 100))
        l->micro = 100000000;
    if (l->micro > 100000000)
        l->micro = 100000000;
    if (l->micro < 1000000)
        l->micro = 1000000;
    p = (l->micro + 500000) / 1000000;
    if (!l->started || (usb ? p > l->shown || p + 2 < l->shown : p < l->shown))
        l->shown = p;
    l->started = 1;
    return l->shown;
}

/* Is the battery empty?  1 = tell iOS, which then shuts down at once; 2 = iOS did not, switch the power off here.  Only without a
 * charger, only after the voltage has been too low for a while, and with the drop from the present current taken out, so that a short load
 * does not count.  In all runs until 227 that voltage was never below 3.76 V in normal use; in the night the battery ran empty it passed
 * 3.40 V 19 minutes and 3.25 V about 10 minutes before the end.  1 stays until a charger is connected. */
#define EMPTY_MV    3400
#define EMPTY_MS    30000u
#define DEAD_MV     3250
#define DEAD_MS     60000u
struct bat_guard { uint32_t empty_ms, dead_ms, state; };
uint32_t j3_bat_guard(struct bat_guard *g, int32_t mv, int32_t ma, uint32_t ms, uint32_t st)
{
    int32_t v = mv - ma * BAT_RINT_MOHM / 1000;
    if (st & ST_VBUS) {
        g->empty_ms = g->dead_ms = g->state = 0;
        return 0;
    }
    if (mv < 2500 || mv > 4500)         /* no such battery: a wrong reading */
        return g->state;
    if (ms > 6000u)
        ms = 6000u;                     /* at least five readings */
    g->empty_ms = v < EMPTY_MV ? g->empty_ms + ms : 0;
    g->dead_ms = v < DEAD_MV ? g->dead_ms + ms : 0;
    if (g->empty_ms >= EMPTY_MS && !g->state)
        g->state = 1;
    if (g->state && g->dead_ms >= DEAD_MS)
        g->state = 2;
    return g->state;
}

/* Torch: registers 14 (boost voltage), 12 (current), 09 (mode), 0f (light), as leds-sm5701.c and
 * sm5701_core.c do.  Values for one register: keep the other bits.  want is the current step + 1, 0 = off;
 * step n is (n + 1) * 10 mA.  mode0 is the mode before the torch was first used. */
#define TORCH_MAX 10u                   /* 100 mA; Samsung uses 200 */
uint32_t j3_torch_reg(uint32_t reg, uint32_t old, uint32_t want, uint32_t usb, uint32_t rev, uint32_t mode0)
{
    if (want > TORCH_MAX)
        want = TORCH_MAX;
    switch (reg) {
    case 0x14u: return (old & ~0xfu) | 5u;                      /* 4.5 V */
    case 0x12u: return (old & ~0x1fu) | (want ? want - 1u : 0u);
    case 0x09u: return (old & ~7u) | (!want ? mode0 & 7u : usb && rev != 4u ? 5u : 1u);
    case 0x0fu: return (old & ~0x13u) | (want ? 1u : 0u);       /* no automatic stop */
    }
    return old;
}

/* In the commpage below the touch data; tools/iosbin/j3probe.c logs it.  seq is odd while the
 * kernel is writing.  err: 1 << 16 iOS was told that the battery is empty, 2 << 16 switched off here, 1 gauge read, 2 gauge switched off, 4 I2C mapping, 8 charger read. */
#define BAT_SHARE_OFF 0xd00u
#define BAT_MAGIC     0x4a334254u /* J3BT */
struct bat_share {
    uint32_t magic, seq, err, polls;
    int32_t mv, ma, percent;
    uint32_t raw_v, raw_i, raw_ocv, raw_soc;    /* raw_soc: levels Android saved, UI | raw << 16 */
    uint32_t chg_status;                        /* SM5701 registers 06-08 */
    uint32_t chg_ctl0, chg_ctl1, chg_id;        /* 09-0c, 0d-0e, 15; first register lowest */
    int32_t level;                              /* what iOS is told, 0 = nothing yet */
};
_Static_assert(sizeof(struct bat_share) == 0x40u, "commpage layout");

#ifndef J3_HOST_TEST
volatile uint32_t j3_bat_empty;         /* see j3_bat_guard; also in the log, err << 16 */
void j3_battery_start(void);
#ifndef J3_BATTERY
void j3_battery_start(void) { }
int j3_torch_set(uint32_t want) { (void)want; return -1; }
#else
#define FGU             0x500u          /* PMIC */
#define FGU_VOLT        (FGU + 0x20u)
#define FGU_OCV         (FGU + 0x24u)
#define FGU_CURT        (FGU + 0x2cu)
#define FGU_USER0       (FGU + 0xa8u)
#define FGU_USER1       (FGU + 0xc8u)
#define PMIC_MOD_EN     0x800u          /* bit 8: gauge */
#define PMIC_RTC_EN     0x808u          /* bits 6 and 7: gauge clocks */

#define I2C2_PA      0x70700000u
#define AP_APB_PA    0x71300000u
#define AP_APB_SET   0x1000u
#define I2C2_EB      (1u << 10)
#define SM5701_ADDR  0x49u
/* Bus registers as in touch.c. */
#define I2C_CTL      0x00u
#define I2C_CMD      0x04u
#define I2C_CLKD0    0x08u
#define I2C_CLKD1    0x0cu
#define I2C_DVD      0x1cu
#define CTL_INT      (1u << 0)
#define CTL_IE       (1u << 3)
#define CTL_EN       (1u << 4)
#define CMD_INT_ACK  (1u << 0)
#define CMD_TX_ACK   (1u << 1)
#define CMD_WRITE    (1u << 2)
#define CMD_READ     (1u << 3)
#define CMD_STOP     (1u << 4)
#define CMD_START    (1u << 5)
#define CMD_ACK      (1u << 6)
#define CMD_BUSY     (1u << 7)

extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern int j3_pmic_write(uint32_t off, uint32_t v);
extern uintptr_t gpt0;

#define bat_io_map  ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
#define bat_tc_alloc ((void *(*)(void (*)(void *, void *), void *))0x800456e9)
#define bat_tc_enter ((int (*)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, \
                               uint32_t, uint32_t, uint32_t))0x800465e9)
#define bat_deadline ((void (*)(uint32_t, uint32_t, uint64_t *))0x8001edbd)
#define commpage_ptr (*(uint8_t *volatile *)0x80457114)

/* iOS's own battery object, IOPMPowerSource.  Addresses for iPhone4,1 13G36 and the order of the calls
 * from square3ang/m0xnu, tools/xnushim/drivers.c (GPL-3.0).  Reporting only. */
#define ps_create     ((void *(*)(void))0x8034aa8d)
#define ps_update     ((void (*)(void *))0x8034ad6d)
#define ps_external   ((void (*)(void *, int))0x8034ae61)
#define ps_can_charge ((void (*)(void *, int))0x8034aebd)
#define ps_installed  ((void (*)(void *, int))0x8034af19)
#define ps_charging   ((void (*)(void *, int))0x8034af75)
#define ps_warn       ((void (*)(void *, int))0x8034afd1)
#define ps_critical   ((void (*)(void *, int))0x8034b02d)
#define ps_current    ((void (*)(void *, uint32_t))0x8034b089)
#define ps_max        ((void (*)(void *, uint32_t))0x8034b0dd)
#define ps_time       ((void (*)(void *, int))0x8034b131)
#define ps_amps       ((void (*)(void *, int))0x8034b189)
#define ps_volts      ((void (*)(void *, uint32_t))0x8034b1e1)
#define ps_adapter    ((void (*)(void *, int))0x8034b291)
#define ps_prop       ((void (*)(void *, const void *, void *))0x8034ae1d)
#define svc_attach    ((int (*)(void *, void *))0x803326dd)
#define svc_register  ((void (*)(void *, uint32_t))0x80333001)
#define os_symbol     ((void *(*)(const char *))0x8031be39)
#define OS_TRUE       (*(void *const *)0x80458660)
#define OS_FALSE      (*(void *const *)0x80458664)
extern void *volatile j3_display_service;       /* disp.c: the parent */
static struct bat_level level;
static struct bat_guard guard;
extern volatile uint32_t j3_dark;
extern void j3_power_off(void);                 /* touch.c */
static void *ps;
static uint32_t ps_state, last_tick;

static void tell_ios(int32_t pct, int32_t mv, int32_t ma, uint32_t st)
{
    int usb = !!(st & ST_VBUS), chg = usb && (st & ST_CHGON) && pct < 100;
    void *full;
    if (!ps_state) {
        if (!j3_display_service)
            return;
        ps_state = 2;                           /* one attempt */
        ps = ps_create();
        if (!ps || !svc_attach(ps, j3_display_service))
            return;
        ps_state = 1;
    } else if (ps_state == 2) {
        return;
    }
    ps_installed(ps, 1);
    ps_max(ps, 100u);
    ps_current(ps, (uint32_t)pct);
    ps_volts(ps, (uint32_t)mv);
    ps_amps(ps, ma);
    ps_external(ps, usb);
    ps_can_charge(ps, usb);
    ps_charging(ps, chg);
    ps_warn(ps, !usb && pct <= 15);
    ps_critical(ps, !usb && j3_bat_empty);      /* SpringBoard then shuts down at once */
    ps_time(ps, chg ? 60 : pct * 5);
    ps_adapter(ps, usb ? 500 : 0);
    full = os_symbol("FullyCharged");
    if (full) {
        ps_prop(ps, full, usb && pct >= 100 ? OS_TRUE : OS_FALSE);
        (*(void (**)(void *))(*(uintptr_t *)full + 0x14u))(full);       /* release */
    }
    ps_update(ps);
    if (ps_state == 1) {
        ps_state = 3;
        svc_register(ps, 0);
    }
}

static uintptr_t i2c2;
static void *bat_tc;
static struct bat_share *bt;
static uint32_t chg_fails;

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static inline uint32_t ticks(void) { return ~rd(gpt0 + 0x30u); }

static int wait_bit(uint32_t reg, uint32_t mask, int set)
{
    uint32_t t0 = ticks(), late;
    do {
        late = ticks() - t0 >= 165u;    /* 5 ms */
        if (!!(rd(i2c2 + reg) & mask) == set)
            return 0;
    } while (!late);
    return -1;
}

static int bus_cmd(uint32_t cmd)
{
    wr(i2c2 + I2C_CMD, cmd);
    if (wait_bit(I2C_CTL, CTL_INT, 1) || wait_bit(I2C_CMD, CMD_BUSY, 0))
        return -1;
    wr(i2c2 + I2C_CMD, (rd(i2c2 + I2C_CMD) & 0xff00u) | CMD_INT_ACK);
    return 0;
}

static int bus_put(uint32_t byte, uint32_t flags)
{
    return bus_cmd(byte << 8 | CMD_WRITE | flags) || wait_bit(I2C_CMD, CMD_ACK, 0) ? -1 : 0;
}

static int bus_init(void)
{
    uintptr_t apb = bat_io_map(AP_APB_PA, 0x2000u);
    i2c2 = bat_io_map(I2C2_PA, 0x1000u);
    if (!apb || !i2c2)
        return -1;
    wr(apb + AP_APB_SET, I2C2_EB);
    __asm__ volatile("dsb" ::: "memory");
    wr(i2c2 + I2C_CTL, rd(i2c2 + I2C_CTL) & ~(CTL_EN | CTL_IE));
    wr(i2c2 + I2C_CLKD0, 64u);          /* 100 kHz */
    if (rd(i2c2 + I2C_CTL) >> 24 >= 7u)
        wr(i2c2 + I2C_DVD, 0x75u);
    wr(i2c2 + I2C_CLKD1, 0);
    wr(i2c2 + I2C_CTL, rd(i2c2 + I2C_CTL) | CTL_EN | CTL_IE);
    wr(i2c2 + I2C_CMD, CMD_INT_ACK);
    return 0;
}

/* One register per transfer, as Samsung does.  Registers 00-02 clear when read: leave them. */
static int chg_read(uint32_t reg, uint32_t n, uint32_t *out)
{
    uint32_t i, v = 0;
    for (i = 0; i < n; i++) {
        if (bus_put(SM5701_ADDR << 1, CMD_START) || bus_put(reg + i, 0) ||
            bus_put(SM5701_ADDR << 1 | 1u, CMD_START) ||
            bus_cmd(CMD_READ | CMD_STOP | CMD_TX_ACK)) {
            wr(i2c2 + I2C_CMD, CMD_STOP);
            return -1;
        }
        v |= ((rd(i2c2 + I2C_CMD) >> 8) & 0xffu) << (8u * i);
    }
    *out = v;
    return 0;
}

static int chg_write(uint32_t reg, uint32_t v)
{
    uint32_t back;
    if (bus_put(SM5701_ADDR << 1, CMD_START) || bus_put(reg, 0) || bus_put(v & 0xffu, CMD_STOP)) {
        wr(i2c2 + I2C_CMD, CMD_STOP);
        return -1;
    }
    return chg_read(reg, 1, &back) || back != (v & 0xffu) ? -1 : 0;
}

/* Torch words for the log, in the commpage below the display's. */
#define TORCH_SHARE_OFF 0xd60u
struct torch_share { uint32_t magic, want, now, err, tries, regs; };
static struct torch_share ts;
static volatile uint32_t torch_want;
static uint32_t torch_mode0;
static uint32_t motor_word;             /* motor.c's result, shares the torch's line in the log: err bits 8-15 */

static void torch_publish(void)
{
    struct torch_share t = ts;
    t.magic = 0x4a33544cu;              /* J3TL */
    t.err |= motor_word;
    if (commpage_ptr)
        *(struct torch_share *)(commpage_ptr + TORCH_SHARE_OFF) = t;
}

static void torch_apply(uint32_t st)
{
    static const uint8_t on_order[4] = { 0x14, 0x12, 0x09, 0x0f }, off_order[2] = { 0x0f, 0x09 };
    uint32_t want = torch_want, usb = !!(st & ST_VBUS), v, id, i, n = want ? 4u : 2u, key;
    static uint32_t done_key;
    key = want ? want << 1 | usb : 0u;
    if (key == done_key || !i2c2)
        return;
    ts.tries++;
    ts.err = 0;
    ts.regs = 0;
    if (chg_read(0x15u, 1, &id))
        ts.err = 0x15u;
    if (!ts.err && !torch_mode0) {
        if (chg_read(0x09u, 1, &v))
            ts.err = 0x09u;
        else
            torch_mode0 = v | 0x100u;
    }
    for (i = 0; i < n && !ts.err; i++) {
        uint32_t reg = want ? on_order[i] : off_order[i];
        if (chg_read(reg, 1, &v) || chg_write(reg, v = j3_torch_reg(reg, v, want, usb, id, torch_mode0)))
            ts.err = reg;
        ts.regs = ts.regs << 8 | (v & 0xffu);
    }
    if (ts.err && want) {               /* never leave it half on */
        torch_want = 0;
        done_key = ~0u;
        if (!chg_read(0x0fu, 1, &v))
            chg_write(0x0fu, v & ~3u);
        if (torch_mode0 && !chg_read(0x09u, 1, &v))
            chg_write(0x09u, (v & ~7u) | (torch_mode0 & 7u));
    } else if (!ts.err) {
        done_key = key;
    }
    ts.want = want;
    ts.now = ts.err ? 0u : want;
    torch_publish();
}

void j3_motor_log(uint32_t v)
{
    motor_word = v << 8;
    torch_publish();
}

/* From mali.c, for SpringBoard: 0 = off, else brightness 1..TORCH_MAX.  The battery thread does the
 * work, because it owns the chip's bus. */
int j3_torch_set(uint32_t want)
{
    uint64_t dl = 0;
    if (!bat_tc || !bt)
        return -1;
    torch_want = want > TORCH_MAX ? TORCH_MAX : want;
    bat_deadline(1u, 1000000u, &dl);
    bat_tc_enter(bat_tc, 0u, 0u, 0u, (uint32_t)dl, (uint32_t)(dl >> 32), 0u, 0u, 1u);
    return 0;
}

/* As Samsung's sprdfgu_hw_init: set only the bits that are missing. */
static void gauge_on(void)
{
    uint32_t v;
    if (!j3_pmic_read(PMIC_MOD_EN, &v) && !(v & 1u << 8))
        j3_pmic_write(PMIC_MOD_EN, v | 1u << 8);
    if (!j3_pmic_read(PMIC_RTC_EN, &v) && (v & 3u << 6) != 3u << 6)
        j3_pmic_write(PMIC_RTC_EN, v | 3u << 6);
}

static void bat_poll(void)
{
    uint32_t en = 0, v = 0, c = 0, ocv = 0, s0 = 0, s1 = 0, st = 0, c0 = 0, c1 = 0, id = 0, err = 0;
    if (j3_pmic_read(PMIC_MOD_EN, &en) || j3_pmic_read(FGU_VOLT, &v) || j3_pmic_read(FGU_CURT, &c) ||
        j3_pmic_read(FGU_OCV, &ocv) || j3_pmic_read(FGU_USER0, &s0) || j3_pmic_read(FGU_USER1, &s1))
        err |= 1u;
    else if (!(en & (1u << 8)))
        err |= 2u;
    if (!i2c2 && bus_init())
        err |= 4u;
    else if (chg_fails >= 3u)
        err |= 8u;                      /* stop asking a chip that does not answer */
    else if (chg_read(0x06u, 3, &st) || chg_read(0x09u, 4, &c0) || chg_read(0x0du, 2, &c1) ||
             chg_read(0x15u, 1, &id)) {
        err |= 8u;
        chg_fails++;
    } else {
        chg_fails = 0;
        torch_apply(st);
    }
    bt->seq++;
    __asm__ volatile("dmb" ::: "memory");
    if (!(err & 3u)) {
        bt->raw_v = v;
        bt->raw_i = c;
        bt->raw_ocv = ocv;
        bt->raw_soc = s0 | s1 << 16;
        bt->mv = j3_bat_mv(v);
        bt->ma = j3_bat_ma(c);
        bt->percent = j3_bat_percent(bt->mv, bt->ma);
    }
    if (!(err & 12u)) {
        bt->chg_status = st;
        bt->chg_ctl0 = c0;
        bt->chg_ctl1 = c1;
        bt->chg_id = id;
    }
    /* The gauge needs a few seconds after it is switched on. */
    if (!err && bt->polls >= 3u && bt->mv > 2500 && bt->mv < 4500) {
        uint32_t now = ticks(), dt = now - last_tick;
        dt = dt < 655360u ? dt * 125u / 4096u : 20000u;
        bt->level = j3_bat_level(&level, bt->mv, bt->ma, dt, st);
        j3_bat_empty = j3_bat_guard(&guard, bt->mv, bt->ma, dt, st);
        last_tick = now;
    }
    bt->err = err | j3_bat_empty << 16;
    bt->polls++;
    __asm__ volatile("dmb" ::: "memory");
    bt->seq++;
    if (!err && bt->level)
        tell_ios(bt->level, bt->mv, bt->ma, st);
    if (!err && j3_bat_empty == 2u)
        j3_power_off();
}

/* While the screen is on, the charger is asked every second, so that the symbol comes at once (Run 240; it took up to 5 s).  1 = nothing new, and
 * the last full look is less than 5 s ago. */
static int charger_same(void)
{
    static uint32_t last;
    uint32_t st = 0, now = ticks();
    if (bt->polls >= 4u && !bt->err && torch_want == ts.want && now - last < 32768u * 9u / 2u && !chg_read(0x06u, 3, &st) &&
        !((st ^ bt->chg_status) & (ST_VBUS | ST_CHGON)))
        return 1;
    last = now;
    return 0;
}

static void bat_step(void *p0, void *p1)
{
    uint64_t dl = 0;
    uint32_t i;
    static uint32_t busy;
    (void)p0; (void)p1;
    if (__atomic_exchange_n(&busy, 1u, __ATOMIC_ACQUIRE)) {     /* a torch request while we are working */
        bat_deadline(50u, 1000000u, &dl);
        bat_tc_enter(bat_tc, 0u, 0u, 0u, (uint32_t)dl, (uint32_t)(dl >> 32), 0u, 0u, 1u);
        return;
    }
    if (!bt && commpage_ptr) {
        struct bat_share *s = (struct bat_share *)(commpage_ptr + BAT_SHARE_OFF);
        for (i = 0; i < sizeof(*s) / 4u; i++)
            if (((volatile uint32_t *)s)[i])
                return;                 /* (busy stays set) iOS uses this space after all: stay off */
        bt = s;
        bt->magic = BAT_MAGIC;
        gauge_on();
    }
    if (bt && !charger_same())
        bat_poll();
    __atomic_store_n(&busy, 0u, __ATOMIC_RELEASE);
    bat_deadline(torch_want != ts.want && bt && !(bt->err & 12u) ? 20u : j3_dark ? 5000u : 1000u, 1000000u, &dl);
    bat_tc_enter(bat_tc, 0u, 0u, 0u, (uint32_t)dl, (uint32_t)(dl >> 32), 0u, 0u, 1u);
}

/* Called from the touch driver's first step, after it has mapped the PMIC bus. */
void j3_battery_start(void)
{
    if (bat_tc)
        return;
    bat_tc = bat_tc_alloc(bat_step, 0);
    if (bat_tc)
        bat_step(0, 0);
}
#endif
#endif
