/*
 * Wi-Fi chip SC2331 (Samsung: "marlin"), first part: once, about a minute after the Home Screen, switch it on, load its
 * first small program over the serial line, switch it off again.  No network in iOS yet.
 *
 * Registers as in the GPL Samsung kernel for this phone: drivers/misc/sprd_dwnload/sprd_power_ctl.c, the regulator and
 * serial drivers, the device tree; checked in TWRP (docs/WIFI.md).  The program is Samsung's and not in this repository:
 * built in only with J3_WIFI=1 (tools/mkxnu_j3.py).
 */
#include <stdint.h>
#ifndef J3_WIFI
void j3_wifi_start(void) { }
#else
#include "wcn_frame.h"
#include "wcn_fdl.h"                    /* made by mkxnu_j3.py: static const uint8_t wcn_fdl[], filled up to 8 KiB */

#define ml_io_map     ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
#define iosleep       ((void (*)(uint32_t))0x80328fd1)
#define thread_start  ((int (*)(void (*)(void *, int), void *, void **))0x80042c15)
#define commpage_ptr  (*(uint8_t *volatile *)0x80457114)
#define REG_SET       0x1000u           /* write-one-to-set and -clear aliases */
#define REG_CLR       0x2000u

#define UART_PA       0x70000000u
#define UART_STS1     0x0cu             /* 7:0 bytes received, 15:8 bytes still to send */
#define AP_APB_PA     0x71300000u
#define UART0_EB      (1u << 13)
#define AP_CKG_PA     0x21500000u
#define UART0_CLK     0x54u             /* 1:0 source (1 = 48 MHz), 10:8 divider */
#define AON_PA        0x402e0000u
#define AUX0_CLK      0x88u             /* 3:0 source, 0 = 32 kHz */
#define AUX0_EB       (1u << 2)         /* in offset 4 */
#define GPIO_PA       0x40280000u
#define RST_BANK      0x400u            /* GPIO 130 = bank 8, bit 2: 0 = held in reset */
#define RST_BIT       (1u << 2)
#define PIN_PA        0x402a0000u       /* U0TXD 0x120, U0RXD 0x124 */
#define PIN_TXD       0x00082001u
#define PIN_RXD       0x0008208au
#define PMIC_PD       0x814u            /* bit set = off */
#define VDDCON_PD     (1u << 13)
#define PMIC_VDDCON   0xa18u            /* 9:0, 600 mV + n * 3.125 mV */
#define VDDCON_1V6    0x140u
#define VDDCON_TWRP   0x15bu            /* where Samsung's kernel had it, with its own correction, while the chip worked */

extern int j3_pmic_map(void);
extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern int j3_pmic_write(uint32_t off, uint32_t v);
extern uintptr_t gpt0;

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static uint32_t ticks(void) { return ~rd(gpt0 + 0x30u); }

/* For j3probe, commpage + 0xce0, eight words: magic, step | error << 8 | answers << 16, first bytes of the version,
 * supply switches before << 16 | on, after << 16 | voltage before, pins, clocks and reset before, bytes received << 16 | time in ms */
#define WIFI_SHARE_OFF 0xce0u
static uint32_t w[8];
static void publish(void)
{
    volatile uint32_t *o = (volatile uint32_t *)(commpage_ptr + WIFI_SHARE_OFF);
    static uint32_t ok;
    uint32_t i;
    if (!commpage_ptr)
        return;
    for (i = 0; !ok && i < 8u; i++)
        if (o[i])
            return;                     /* in use after all */
    ok = 1;
    for (i = 1; i < 8u; i++)
        o[i] = w[i];
    o[0] = 0x4a335746u;                 /* J3WF */
}
static void step(uint32_t n) { w[1] = (w[1] & ~0xffu) | n; publish(); }

static uintptr_t uart, gpio;
static uint8_t raw[WCN_DATA + 8u], wire[WCN_WIRE];
static struct wcn_rx rx;

static void reset_pin(uint32_t high)
{
    uintptr_t b = gpio + RST_BANK;
    wr(b, high ? rd(b) | RST_BIT : rd(b) & ~RST_BIT);
    wr(b + 4u, rd(b + 4u) | RST_BIT);   /* readable */
    wr(b + 8u, rd(b + 8u) | RST_BIT);   /* output */
}

static int put(const uint8_t *b, uint32_t n)
{
    uint32_t idle = 0;
    while (n) {
        if ((rd(uart + UART_STS1) >> 8 & 0xffu) < 64u) {
            wr(uart, *b++);
            n--;
            idle = 0;
        } else if (++idle > 200u)
            return -1;
        else
            iosleep(1);
    }
    return 0;
}

static uint32_t get(uint32_t ms)
{
    uint32_t t0 = ticks(), late, n;
    do {
        late = ticks() - t0 > ms * 33u;
        while (rd(uart + UART_STS1) & 0xffu) {
            w[7] += 0x10000u;
            n = wcn_feed(&rx, rd(uart + 4u) & 0xffu);
            if (n)
                return n;
        }
        iosleep(1);
    } while (!late);
    return 0;
}

/* a command with n bytes at raw + 4; 0 = acknowledged */
static int ask(uint32_t cmd, uint32_t n)
{
    if (put(wire, wcn_pack(wire, raw, cmd, n)) || get(1500u) != 6u || rx.b[0] || rx.b[1] != 0x80u)
        return -1;
    w[1] += 0x10000u;
    return 0;
}

static void where(uint32_t len)         /* address 0x80000000, length 8 KiB */
{
    uint32_t i;
    for (i = 0; i < len; i++)
        raw[4u + i] = i == 0u ? 0x80u : i == 6u ? 0x20u : 0;
}

static uint32_t load(void)
{
    static const uint8_t hello[3] = { 0x7e, 0x7e, 0x7e };
    uint32_t i, k, n = 0;
    for (i = 0; !n && i < 40u; i++) {
        if (put(hello, 3u))
            return 10u;
        n = get(50u);
    }
    if (!n || rx.b[1] != 0x81u)
        return 11u;
    w[2] = (uint32_t)rx.b[4] << 24 | (uint32_t)rx.b[5] << 16 | (uint32_t)rx.b[6] << 8 | rx.b[7];
    step(5);
    iosleep(20);
    while (rd(uart + UART_STS1) & 0xffu)
        (void)rd(uart + 4u);
    rx.n = rx.open = rx.esc = 0;
    if (ask(0, 0))
        return 12u;
    where(8);
    if (ask(1, 8))
        return 13u;
    step(6);
    for (i = 0; i < sizeof(wcn_fdl); i += WCN_DATA) {
        for (k = 0; k < WCN_DATA; k++)
            raw[4u + k] = wcn_fdl[i + k];
        if (ask(2, WCN_DATA))
            return 14u;
        publish();
    }
    step(7);
    if (ask(3, 0))
        return 15u;
    where(4);
    return ask(4, 4) ? 16u : 0;
}

static uint32_t try_it(void)
{
    uintptr_t apb = ml_io_map(AP_APB_PA, 0x3000u), ckg = ml_io_map(AP_CKG_PA, 0x1000u), aon = ml_io_map(AON_PA, 0x3000u),
              pin = ml_io_map(PIN_PA, 0x1000u);
    uint32_t pd, vol, aux_was, eb_was, clk_was, err = 0;
    uart = ml_io_map(UART_PA, 0x1000u);
    gpio = ml_io_map(GPIO_PA, 0x1000u);
    if (!apb || !ckg || !aon || !pin || !uart || !gpio || j3_pmic_map())
        return 1u;
    if (j3_pmic_read(PMIC_PD, &pd) || j3_pmic_read(PMIC_VDDCON, &vol))
        return 2u;
    aux_was = rd(aon + 4u) & AUX0_EB;
    eb_was = rd(apb) & UART0_EB;
    clk_was = rd(ckg + UART0_CLK);
    w[3] = pd << 16;
    w[4] = vol;
    w[5] = (rd(pin + 0x120u) & 0xffffu) << 16 | (rd(pin + 0x124u) & 0xffffu);
    w[6] = (clk_was & 0xffffu) << 16 | (rd(aon + AUX0_CLK) & 0xfu) << 8 | (aux_was ? 0x20u : 0) | (eb_was ? 0x10u : 0) |
           (rd(gpio + RST_BANK) & RST_BIT ? 1u : 0) | (rd(gpio + RST_BANK + 4u) & RST_BIT ? 2u : 0) |
           (rd(gpio + RST_BANK + 8u) & RST_BIT ? 4u : 0);
    step(2);
    if (!(pd & VDDCON_PD))
        return 3u;                      /* on already: somebody else uses it */
    if (rd(aon + AUX0_CLK) & 0xfu)
        return 4u;                      /* not as in TWRP: look first */
    if (rd(pin + 0x120u) != PIN_TXD)    /* only this chip is on these two pins; values as in TWRP */
        wr(pin + 0x120u, PIN_TXD);
    if (rd(pin + 0x124u) != PIN_RXD)
        wr(pin + 0x124u, PIN_RXD);

    /* serial line: 48 MHz / 417 = 115200, 8 bits, one stop bit, no interrupts, no flow control */
    wr(ckg + UART0_CLK, (clk_was & ~0x703u) | 1u);
    wr(apb + REG_SET, UART0_EB);
    __asm__ volatile("dsb" ::: "memory");
    wr(uart + 0x10u, 0);
    wr(uart + 0x14u, ~0u);
    wr(uart + 0x20u, 0x4040u);
    wr(uart + 0x24u, 417u);
    wr(uart + 0x28u, 0);
    wr(uart + 0x18u, 0x1cu);
    wr(uart + 0x1cu, 0x3e40u);
    while (rd(uart + UART_STS1) & 0xffu)
        (void)rd(uart + 4u);
    step(3);

    reset_pin(0);
    vol &= 0x3ffu;
    if ((vol < VDDCON_1V6 || vol > VDDCON_TWRP) && j3_pmic_write(PMIC_VDDCON, (w[4] & ~0x3ffu) | VDDCON_1V6))
        err = 5u;
    if (!err && (j3_pmic_read(PMIC_PD, &pd) || j3_pmic_write(PMIC_PD, pd & ~VDDCON_PD)))
        err = 6u;
    if (!err) {
        if (!j3_pmic_read(PMIC_PD, &pd))
            w[3] |= pd;
        wr(aon + 4u + REG_SET, AUX0_EB);
        iosleep(2);
        reset_pin(1);
        iosleep(101);
        step(4);
        err = load();
    }
    /* off again, whatever happened; three tries, because the supply must not stay on */
    reset_pin(0);
    for (vol = 0; vol < 3u; vol++) {
        if (!j3_pmic_read(PMIC_PD, &pd) && (pd & VDDCON_PD || !j3_pmic_write(PMIC_PD, pd | VDDCON_PD)))
            break;
        iosleep(1);
    }
    if (vol == 3u)
        err |= 0x80u;
    if (!j3_pmic_read(PMIC_PD, &pd))
        w[4] = (w[4] & 0xffffu) | pd << 16;
    if (!aux_was)
        wr(aon + 4u + REG_CLR, AUX0_EB);
    if (!eb_was)
        wr(apb + REG_CLR, UART0_EB);
    __asm__ volatile("dsb" ::: "memory");
    wr(ckg + UART0_CLK, clk_was);
    return err;
}

static void wifi_thread(void *arg, int r)
{
    uint32_t i, t0, err;
    (void)arg; (void)r;
    for (i = 0; i < 180u; i++)
        iosleep(1000);
    step(1);
    t0 = ticks();
    err = try_it();
    w[1] |= err << 8;
    w[7] += ((ticks() - t0) / 33u) & 0xffffu;
    if (!err)
        step(8);
    publish();
    for (;;)
        iosleep(3600000u);
}

void j3_wifi_start(void)
{
    static void *th;
    if (!th)
        (void)thread_start(wifi_thread, 0, &th);
}
#endif
