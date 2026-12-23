/*
 * Wi-Fi chip SC2331 (Samsung: "marlin"), first parts: once, about a minute after the Home Screen, switch it on, load its
 * first small program over the serial line (Run 187), find it on its SDIO controller and ask for its number (Run 188),
 * switch it off again.  No network in iOS yet.
 *
 * Registers as in the GPL Samsung kernel for this phone: drivers/misc/sprd_dwnload/sprd_power_ctl.c, the regulator and
 * serial drivers, drivers/mmc/host/sdhost.h, drivers/misc/sdiodev/sdio_dev.c, the device tree; checked in TWRP (docs/WIFI.md).  The program is Samsung's and not in this repository:
 * built in only with J3_WIFI=1 (tools/mkxnu_j3.py).
 */
#include <stdint.h>
#ifndef J3_WIFI
void j3_wifi_start(void) { }
#else
#include "wcn_frame.h"
#include "wcn_sdio.h"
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

#define SDIO_PA       0x20400000u       /* same kind of controller as the storage's (emmc.c), but another one */
#define SDIO1_CLK     0x40u             /* in AP_CKG: 1:0 source, 1 = 76.8 MHz */
#define AP_AHB_PA     0x20e00000u
#define SDIO1_EB      (1u << 9)
#define PIN_SD1       0xf8u             /* clock, command, four data pins */
#define PIN_SD1_CLK   0x00082001u
#define PIN_SD1_OTHER 0x00003084u
#define DMA_PA        0x9fe40000u       /* in the uncached 1 MiB section at 0x9fe00000; emmc.c uses its first 32 KiB */

extern int j3_pmic_map(void);
extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern int j3_pmic_write(uint32_t off, uint32_t v);
extern uintptr_t gpt0;

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static uint32_t ticks(void) { return ~rd(gpt0 + 0x30u); }

/* For j3probe, commpage + 0xce0, eight words: magic, step | error << 8 | answers << 16, chip number, answer to CMD5 (voltages,
 * functions), supply switches after << 16 | card address, last error status of the controller, state of the channels
 * (room to write << 16 | status << 8 | functions ready), bytes received << 16 | time in ms.  Run 187 had other words. */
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

/* ---- SDIO: one data line, 400 kHz, no interrupts; every wait has an end ---- */
static uintptr_t sd;
static inline void wr16(uintptr_t a, uint32_t v) { *(volatile uint16_t *)a = (uint16_t)v; }
static inline void wr8(uintptr_t a, uint32_t v) { *(volatile uint8_t *)a = (uint8_t)v; }
#define SD_ERRORS  0x03ff8000u
#define SD_CMD_END 1u
#define SD_ALL_END 2u
#define R4         0x02u
#define R1         0x1au

static void sd_reset(uint32_t what)
{
    uint32_t t0 = ticks();
    wr8(sd + 0x2fu, 8u | what);
    while (*(volatile uint8_t *)(sd + 0x2fu) & what && ticks() - t0 < 330u)
        ;
}

/* n = 0: only a command; else n bytes between DMA_PA and the chip */
static int sd_cmd(uint32_t index, uint32_t arg, uint32_t kind, uint32_t n, int write, uint32_t *answer)
{
    uint32_t want = SD_CMD_END | (n ? SD_ALL_END : 0), got = 0, st, t0;
    wr8(sd + 0x2eu, 0x0eu);
    wr(sd + 0x30u, ~0u);
    wr(sd + 0x34u, want | SD_ERRORS);
    wr(sd + 0x38u, want | SD_ERRORS);   /* as in emmc.c; the line to the CPU is not enabled */
    if (n) {
        wr16(sd + 4u, n | 0x7000u);
        wr16(sd + 6u, 1u);
        wr(sd, DMA_PA);
    }
    wr(sd + 8u, arg);
    __asm__ volatile("dsb sy" ::: "memory");
    wr(sd + 0x0cu, (index << 8 | (n ? 0x20u : 0) | kind) << 16 | (n ? (write ? 1u : 0x11u) : 0));
    t0 = ticks();
    while ((got & want) != want) {
        uint32_t t = ticks() - t0;
        st = rd(sd + 0x30u);
        wr(sd + 0x30u, st);
        got |= st;
        if (st & SD_ERRORS || t > 3300u) {
            w[5] = st & SD_ERRORS ? st : 0xffff0000u | index;
            sd_reset(6u);
            wr(sd + 0x34u, 0);
            wr(sd + 0x38u, 0);
            return -1;
        }
        if (t > 66u)
            iosleep(1);
    }
    wr(sd + 0x34u, 0);
    wr(sd + 0x38u, 0);
    if (answer)
        *answer = kind ? rd(sd + 0x10u) : 0;
    __asm__ volatile("dmb sy" ::: "memory");
    return 0;
}

/* one byte of the chip's registers; -1 = error */
static int reg(int write, uint32_t func, uint32_t addr, uint32_t data)
{
    uint32_t a;
    if (sd_cmd(52, CMD52(write, func, addr, data), R1, 0, 0, &a))
        return -1;
    if (a & 0xcb00u) {
        w[5] = a;
        return -1;
    }
    return (int)(a & 0xffu);
}

/* bytes waiting in a channel, or room in one that takes data; -1 = error */
static int32_t chan_len(uint32_t chan)
{
    int a = reg(0, 0, 0x800u + 4u * chan, 0), b = reg(0, 0, 0x801u + 4u * chan, 0), c = reg(0, 0, 0x802u + 4u * chan, 0);
    return a < 0 || b < 0 || c < 0 || a == 0xff || b == 0xff || c == 0xff ? -1 : a | b << 8 | c << 16;
}

#define CH_TO_CHIP   3u
#define CH_FROM_CHIP 12u                /* bit 4 of register 0x841 */

static uint32_t sdio_part(void)
{
    volatile uint8_t *dma = (volatile uint8_t *)DMA_PA;
    uint8_t p[12];
    uint32_t i, a = 0, rca, div, n;
    int32_t len;
    int v = 0;
    wr(sd + 0x38u, 0);
    wr(sd + 0x34u, 0);
    sd_reset(1u);
    wr(sd + 0x80u, 3u);
    wr(sd + 0x84u, 3u);
    wr(sd + 0x88u, 3u);
    wr8(sd + 0x28u, 0);                 /* one data line, simple DMA */
    wr16(sd + 0x3eu, 0);
    div = wcn_div(96000000u, 400000u);
    wr16(sd + 0x2cu, 0);
    wr16(sd + 0x2cu, (div & 0x300u) >> 2 | (div & 0xffu) << 8 | 1u);
    for (i = 0; i < 20u && !(rd(sd + 0x2cu) & 2u); i++)
        iosleep(1);
    if (i == 20u)
        return 20u;
    wr16(sd + 0x2cu, (rd(sd + 0x2cu) & 0xffffu) | 4u);
    iosleep(10);
    step(8);

    (void)sd_cmd(0, 0, 0, 0, 0, 0);
    for (i = 0; i < 20u && sd_cmd(5, 0, R4, 0, 0, &a); i++)
        iosleep(20);
    if (i == 20u)
        return 21u;
    w[3] = a;
    if (!(a & 0x360080u))
        return 22u;                     /* no voltage in common */
    n = a & 0x360080u;
    for (i = 0; i < 50u; i++) {
        if (sd_cmd(5, n, R4, 0, 0, &a))
            return 23u;
        if (a >> 31)
            break;
        iosleep(10);
    }
    w[3] = a;
    if (i == 50u)
        return 24u;
    if (sd_cmd(3, 0, R1, 0, 0, &rca) || !(rca >> 16))
        return 25u;
    w[4] = rca >> 16;
    if (sd_cmd(7, rca & 0xffff0000u, R1, 0, 0, 0))
        return 26u;
    step(9);

    if ((v = reg(0, 0, 2, 0)) < 0 || reg(1, 0, 2, (uint32_t)v | 2u) < 0)       /* function 1 on */
        return 27u;
    for (i = 0; i < 50u && ((v = reg(0, 0, 3, 0)) < 0 || !(v & 2)); i++)
        iosleep(10);
    if (i == 50u)
        return 28u;
    w[6] = (uint32_t)v;
    if (reg(1, 0, 0x110u, 0) < 0 || reg(1, 0, 0x111u, 2) < 0)                   /* its blocks: 512 bytes */
        return 29u;
    step(10);

    for (i = 0; i < 50u && (len = chan_len(CH_TO_CHIP)) < 12; i++)
        iosleep(10);
    if (i == 50u)
        return 30u;
    w[6] |= (uint32_t)len << 16;
    n = wcn_ask_chip(p);
    for (i = 0; i < n; i++)
        dma[i] = p[i];
    if (sd_cmd(53, CMD53(1, 1, CH_TO_CHIP, n), R1, n, 1, &a) || a & 0xcb00u)
        return 31u;
    step(11);
    for (i = 0; i < 100u; i++) {
        v = reg(0, 0, 0x841u, 0);
        if (v >= 0 && v != 0xff && v & 0x10)
            break;
        iosleep(10);
    }
    w[6] |= (uint32_t)(v & 0xff) << 8;
    if (i == 100u)
        return 32u;
    len = chan_len(CH_FROM_CHIP);
    if (len < 4 || len > 64)
        return 33u;
    for (i = 0; i < 64u; i++)
        dma[i] = 0;
    if (sd_cmd(53, CMD53(0, 1, CH_FROM_CHIP, (uint32_t)len), R1, (uint32_t)len, 0, &a) || a & 0xcb00u)
        return 34u;
    w[2] = (uint32_t)dma[0] << 24 | (uint32_t)dma[1] << 16 | (uint32_t)dma[2] << 8 | dma[3];
    return w[2] >> 8 == 0x2331u ? 0 : 35u;
}

static uint32_t try_sdio(uintptr_t ckg, uintptr_t pin)
{
    uintptr_t ahb = ml_io_map(AP_AHB_PA, 0x3000u);
    uint32_t i, err, eb_was, clk_was;
    sd = ml_io_map(SDIO_PA, 0x1000u);
    if (!ahb || !sd)
        return 19u;
    eb_was = rd(ahb) & SDIO1_EB;
    clk_was = rd(ckg + SDIO1_CLK);
    for (i = 0; i < 6u; i++) {          /* pins as in TWRP; only this chip is on them */
        uint32_t want = i ? PIN_SD1_OTHER : PIN_SD1_CLK;
        if (rd(pin + PIN_SD1 + 4u * i) != want)
            wr(pin + PIN_SD1 + 4u * i, want);
    }
    wr(ckg + SDIO1_CLK, (clk_was & ~3u) | 1u);
    wr(ahb + REG_SET, SDIO1_EB);
    __asm__ volatile("dsb" ::: "memory");
    iosleep(50);                        /* the first program starts */
    err = sdio_part();
    wr(sd + 0x38u, 0);
    wr(sd + 0x34u, 0);
    wr16(sd + 0x2cu, 0);
    __asm__ volatile("dsb" ::: "memory");
    if (!eb_was)
        wr(ahb + REG_CLR, SDIO1_EB);
    wr(ckg + SDIO1_CLK, clk_was);
    return err;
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
    if (((vol & 0x3ffu) < VDDCON_1V6 || (vol & 0x3ffu) > VDDCON_TWRP) && j3_pmic_write(PMIC_VDDCON, (vol & ~0x3ffu) | VDDCON_1V6))
        err = 5u;
    if (!err && (j3_pmic_read(PMIC_PD, &pd) || j3_pmic_write(PMIC_PD, pd & ~VDDCON_PD)))
        err = 6u;
    if (!err) {
        wr(aon + 4u + REG_SET, AUX0_EB);
        iosleep(2);
        reset_pin(1);
        iosleep(101);
        step(4);
        err = load();
        if (!err)
            err = try_sdio(ckg, pin);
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
        step(12);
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
