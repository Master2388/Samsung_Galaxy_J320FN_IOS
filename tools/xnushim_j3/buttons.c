/*
 * Physical buttons, polled: home and volume up on the SCI keypad (0x40250000), power and volume
 * down on the PMIC's EIC inputs 2 and 10.
 *
 * Register use follows the GPL Samsung kernel for this phone: drivers/input/keyboard/sc_keypad.c,
 * drivers/gpio/gpio-eic.c and the SM-J320FN device tree.  Has its own thread call, so buttons do
 * not depend on the touch chip.
 */
#include <stdint.h>

#define BTN_HOME   1u
#define BTN_POWER  2u
#define BTN_VOLUP  4u
#define BTN_VOLDN  8u

/* Keypad matrix, row 0: columns 0 and 1 are volume up, column 2 is home. */
static uint32_t key_at(uint32_t row, uint32_t col)
{
    return row ? 0u : col < 2u ? BTN_VOLUP : col == 2u ? BTN_HOME : 0u;
}

/* Apply one look at the keypad to the held keys.  raw has press bits 0-3 and release bits 4-7 for
 * four slots; status has 8 bits a slot: column 2:0, row 6:4, down 7.  If a key was both pressed
 * and released since the last look, the down bit says how it ended. */
uint32_t j3_keys_update(uint32_t held, uint32_t raw, uint32_t status)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        uint32_t s = status >> (8u * i), key = key_at((s >> 4) & 7u, s & 7u);
        uint32_t press = (raw >> i) & 1u, release = (raw >> (4u + i)) & 1u;
        if (press && release)
            press = (s >> 7) & 1u;
        if (press)
            held |= key;
        else if (release)
            held &= ~key;
    }
    return held;
}

/* Every state in order, so that a quick double press survives slow polling: hist has the last eight
 * states, 4 bits each, newest lowest. */
struct btn_log { uint32_t hist, changes; };
static void log_state(struct btn_log *l, uint32_t held)
{
    if ((l->hist & 15u) == held && l->changes)
        return;
    l->hist = l->hist << 4 | held;
    l->changes++;
}

/* Record one look at the keypad.  other is the buttons that are not on the keypad.  A key with both a
 * press and a release since the last look went to the other state and back at least once. */
uint32_t j3_keys_log(struct btn_log *l, uint32_t held, uint32_t other, uint32_t raw, uint32_t status)
{
    uint32_t i, next = j3_keys_update(held, raw, status);
    for (i = 0; i < 4u; i++) {
        uint32_t s = status >> (8u * i), key = key_at((s >> 4) & 7u, s & 7u);
        if (key && (raw >> i & 1u) && (raw >> (4u + i) & 1u)) {
            log_state(l, (held ^ key) | other);
            log_state(l, held | other);
        }
    }
    log_state(l, next | other);
    return next;
}

/* EIC inputs are high while the button is held. */
uint32_t j3_eic_keys(uint32_t data)
{
    return (data & (1u << 2) ? BTN_POWER : 0u) | (data & (1u << 10) ? BTN_VOLDN : 0u);
}

/* Shared with user space at commpage + 0xfc0, after the touch data; see tools/iosbin/j3touchd.c. */
#define BTN_SHARE_OFF 0xfc0u
#define BTN_MAGIC     0x4a33424eu /* J3BN */
struct btn_share { uint32_t magic, held, changes, err, eic, raw, hist, both; };

#ifndef J3_HOST_TEST
#define KPD_PA       0x40250000u
#define AON_APB_PA   0x402e0000u
#define KPD_CTRL     0x00u
#define KPD_INT_EN   0x04u
#define KPD_INT_RAW  0x08u
#define KPD_INT_CLR  0x10u
#define KPD_POLARITY 0x18u
#define KPD_DEBOUNCE 0x1cu
#define KPD_CLK_DIV  0x28u
#define KPD_STATUS   0x2cu
#define EIC_DATA     0x100u          /* PMIC */
#define EIC_DMSK     0x104u
#define EIC_BITS     ((1u << 2) | (1u << 10))
#define PMIC_MOD_EN  0x800u          /* bit 3: EIC */
#define PMIC_RTC_EN  0x808u          /* bit 3: EIC */

extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern int j3_pmic_write(uint32_t off, uint32_t v);

#define btn_io_map  ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
#define btn_tc_alloc ((void *(*)(void (*)(void *, void *), void *))0x800456e9)
#define btn_tc_enter ((int (*)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, \
                               uint32_t, uint32_t, uint32_t))0x800465e9)
#define btn_deadline ((void (*)(uint32_t, uint32_t, uint64_t *))0x8001edbd)
#define commpage_ptr (*(uint8_t *volatile *)0x80457114)

/* Volume up + home held for 3 s: restart into TWRP.  The bootloader reads the same two buttons as
 * "recovery"; volume down + home would mean download mode if still held at the reset (Run 155).
 * j3touchd sees the same hold and writes all files out; the restart follows 10 s after the hold began.
 * iOS's own reboot(0) is not used: in Run 155 it had not closed /var after 25 s. */
#define COMBO        (BTN_HOME | BTN_VOLUP)
#define COMBO_HOLD   (3u * 32768u)
#define COMBO_FORCE  (10u * 32768u)

static uintptr_t kpd, iram;
static void *btn_tc;
static struct btn_share *bs;
static uint32_t keypad_held, eic_held, eic_ok, setup_done, combo_since, combo_on;
static uint32_t recovery_req;
extern volatile uint32_t j3_restarting;      /* shim_hw.c */
extern void (*volatile j3_halt_fn)(void);
extern uintptr_t gpt0;
static struct btn_log blog = { 0, 1 };

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

/* As Samsung's kernel does for "reboot recovery" (sec-reboot.c, sys_reset.c): leave a note for the
 * bootloader in internal memory and in the power chip, then let the chip watchdog run out.  The
 * bootloader of this phone checks the same address for the same pattern. */
#define INFORM2          0xf8cu
#define INFORM3          0xf90u
#define PMIC_RST_MONITOR 0x924u
#define WDG              0x40u          /* PMIC: +0 low, +4 high, +8 control, +20 lock */
static void restart_recovery(void)
{
    uint32_t v;
    if (j3_restarting)
        return;                         /* a second call would restart the countdown */
    j3_restarting = 1;
    if (iram) {
        wr(iram + INFORM2, 0x12345678u);
        wr(iram + INFORM3, 0x12345674u);
    }
    j3_pmic_write(PMIC_RST_MONITOR, 0x20u);
    if (!j3_pmic_read(PMIC_MOD_EN, &v))
        j3_pmic_write(PMIC_MOD_EN, v | 1u << 2);
    if (!j3_pmic_read(PMIC_RTC_EN, &v))
        j3_pmic_write(PMIC_RTC_EN, v | 1u << 2);
    j3_pmic_write(WDG + 0x20u, 0xe551u);
    j3_pmic_write(WDG + 0x08u, 1u << 2);
    j3_pmic_write(WDG + 0x04u, 0);
    j3_pmic_write(WDG + 0x00u, 16384u);         /* half a second */
    j3_pmic_write(WDG + 0x08u, 1u << 1 | 1u << 2 | 1u << 3);    /* count, then reset */
}

static void on_halt(void)
{
    if (!recovery_req)
        return;
    restart_recovery();
    for (;;)
        ;
}

static int pmic_set(uint32_t off, uint32_t bits)
{
    uint32_t v;
    if (j3_pmic_read(off, &v))
        return -1;
    return (v & bits) == bits ? 0 : j3_pmic_write(off, v | bits);
}

static void btn_setup(void)
{
    uintptr_t aon = btn_io_map(AON_APB_PA, 0x3000u);
    iram = btn_io_map(0, 0x1000u);
    j3_halt_fn = on_halt;
    kpd = btn_io_map(KPD_PA, 0x1000u);
    if (aon && kpd) {
        wr(aon + 0x1000u + 0x00u, 1u << 8);     /* keypad clock (write-one-to-set) */
        wr(aon + 0x1000u + 0x10u, 1u << 1);     /* its 32 kHz clock */
        __asm__ volatile("dsb" ::: "memory");
        wr(kpd + KPD_INT_EN, 0);                /* polled: never raise an interrupt */
        wr(kpd + KPD_INT_CLR, 0xfffu);
        wr(kpd + KPD_POLARITY, 0xffffu);
        wr(kpd + KPD_CLK_DIV, 1u);
        wr(kpd + KPD_DEBOUNCE, 5u);
        wr(kpd + KPD_CTRL, (rd(kpd + KPD_CTRL) & ~0xffff02u) | 0x30000u | 0x700u | 1u);
    } else {
        bs->err |= 1u;
        kpd = 0;
    }
    eic_ok = !pmic_set(PMIC_MOD_EN, 1u << 3) && !pmic_set(PMIC_RTC_EN, 1u << 3) &&
             !pmic_set(EIC_DMSK, EIC_BITS);
    if (!eic_ok)
        bs->err |= 2u;
}

static void btn_step(void *p0, void *p1)
{
    uint64_t dl = 0;
    uint32_t raw, status, v;
    (void)p0; (void)p1;
    if (!bs && commpage_ptr) {
        bs = (struct btn_share *)(commpage_ptr + BTN_SHARE_OFF);
        bs->magic = BTN_MAGIC;
    }
    if (bs && !setup_done) {
        setup_done = 1;
        btn_setup();
    } else if (bs) {
        if (kpd && (raw = rd(kpd + KPD_INT_RAW) & 0xffu)) {
            status = rd(kpd + KPD_STATUS);
            wr(kpd + KPD_INT_CLR, raw);
            keypad_held = j3_keys_log(&blog, keypad_held, eic_held, raw, status);
            bs->raw = raw;
            if (raw & raw >> 4 & 15u)
                bs->both++;             /* times that polling alone would have lost a press */
        }
        if (eic_ok && !j3_pmic_read(EIC_DATA, &v)) {
            bs->eic = v;
            eic_held = j3_eic_keys(v);
        }
        log_state(&blog, keypad_held | eic_held);
        if (gpt0) {
            uint32_t now = ~rd(gpt0 + 0x30u);
            if (!recovery_req && (keypad_held | eic_held) != COMBO) {
                combo_on = 0;
            } else if (!combo_on) {
                combo_on = 1;
                combo_since = now;
            } else if (now - combo_since >= COMBO_FORCE) {
                restart_recovery();
            } else if (now - combo_since >= COMBO_HOLD) {
                recovery_req = 1;
            }
        }
        if (blog.changes - 1u != bs->changes) {
            bs->held = keypad_held | eic_held;
            bs->hist = blog.hist;
            __asm__ volatile("dmb" ::: "memory");
            bs->changes = blog.changes - 1u;
        }
    }
    btn_deadline(20u, 1000000u, &dl);
    btn_tc_enter(btn_tc, 0u, 0u, 0u, (uint32_t)dl, (uint32_t)(dl >> 32), 0u, 0u, 1u);
}

/* Called from the touch driver's first step, after it has mapped the PMIC bus. */
void j3_buttons_start(void)
{
    if (btn_tc)
        return;
    btn_tc = btn_tc_alloc(btn_step, 0);
    if (btn_tc)
        btn_step(0, 0);
}
#endif
