/*
 * Wi-Fi chip SC2331 (Samsung: "marlin"), first parts: once, soon after iOS has drawn its first picture, switch it on, load its
 * first small program over the serial line (Run 187), find it on its SDIO controller and ask for its number (Run 188),
 * send the main firmware and this phone's radio settings from a file on SYSTEM (Run 189), look for networks (Run 193),
 * then stay on as iOS's connection en0 (wifi_net.h, Run 194).  Joining a network is not done yet.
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
#include "wcn_msg.h"
#include "hostid.h"
#include "wcn_fdl.h"                    /* made by mkxnu_j3.py: static const uint8_t wcn_fdl[], filled up to 8 KiB */

#define ml_io_map     ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
#define iosleep       ((void (*)(uint32_t))0x80328fd1)
#define thread_start  ((int (*)(void (*)(void *, int), void *, void **))0x80042c15)
#define read_random   ((void (*)(void *, uint32_t))0x800b1821)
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
#define VDDPA_PD      (1u << 11)        /* vddwifipa, the radio's amplifier */
#define PMIC_VDDPA    0x818u            /* 7:0, 1.2 V + n * 10 mV; 3.32 V in TWRP */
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

/* For j3probe, commpage + 0xce0, eight words: magic, step | error << 8 | answers << 16; then until step 17: chip number, ms until
 * the ready signal << 16 | how it was seen << 8 (1 line, 2 latch) | fast, card address, controller error, 0, serial bytes << 16.
 * From step 18: networks << 24 | their frames << 16 | strongest signal, ms from the first scan to the first fault, or to the
 * last data << 16 | faults << 8 | times woken, supply switches after << 16 | scans done << 8 | first unknown message, last error
 * status of the controller, Wi-Fi channels heard << 16 | other data channels << 8 | flags (1 awake, 2 open answered, 4 scan
 * answered, 8 scan done, 16 data came without the data line, 32 with it, 64 a code was not 0), messages << 24 | last unknown one << 16. From step 23: networks in the list << 24 |
 * frames << 16 | signal, what is attached (1 en0, 2 controller, 4 interface, 8 family, 16 device ID) << 24 | last unknown request (0x8000 =
 * set) << 8 | faults, scans << 24 | asked by iOS << 16 | joins << 12 | asked by iOS << 8 | results told again << 4 | last
 * message to iOS that needed another try, controller error, requests from iOS << 16 | networks given to iOS, times
 * woken << 17 | Wi-Fi switch << 16.  Last word 15:0: time in ms. * Once connected (Run 203): the second word is frames sent << 16 | received, and with step 0x50 the error field in the fifth is
 * frames lost << 8 | what was seen (wcn_kind(), 0x20 new group key, 0x40 a message to iOS was lost).
 * Since Run 206: last word 15:0 = longest time without a free channel since the last join, ms; the reason in step 0x51 has bit 15
 * set when a search for networks ran shortly before.
 * No names or addresses of networks. */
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

/* ---- the file on SYSTEM: firmware and settings, read with the kernel's own functions ---- */
#define FW_FILE       "/usr/share/j3wifi.bin"
#define FW_LEN        0xc0000u
#define RF_LEN        0x1000u
#define MAC_LEN       4096u             /* this phone's Wi-Fi address in the first 6 bytes, serial number from byte 8 (or 0) */
#define FW_PART       0x20000u
#define ctx_kernel    ((void *(*)(void))0x80103365)
#define ctx_cred      ((void *(*)(void *))0x801033e9)
#define vnode_open    ((int (*)(const char *, int, int, int, void **, void *))0x800ec85d)
#define vnode_close   ((int (*)(void *, int, void *))0x800ec919)
#define vn_rdwr       ((int (*)(int, void *, void *, int, uint32_t, uint32_t, int, int, void *, int *, void *))0x80100161)
#define kernproc      (*(void *volatile *)0x80412134)
static void give_serial(char *sn);
static void *file;
static uint32_t chunk[1024];

/* one 4 KiB piece into chunk */
static int file_read(uint32_t off)
{
    int left = -1;
    return vn_rdwr(0, file, chunk, sizeof(chunk), off, 0, 2, 0, ctx_cred(ctx_kernel()), &left, kernproc) || left ? -1 : 0;
}

static uint32_t file_open(void)
{
    uint32_t off, sum = 0;
    if (vnode_open(FW_FILE, 1, 0, 0, &file, ctx_kernel()) || !file)
        return 40u;
    for (off = 0; off < FW_LEN + RF_LEN + MAC_LEN; off += sizeof(chunk)) {
        if (file_read(off))
            return 41u;
        sum = wcn_sum(sum, chunk, sizeof(chunk));
    }
    if (sum != WCN_FILE_SUM)
        return 42u;
    give_serial((char *)chunk + 8);     /* the last piece is still there */
    return 0;
}

static void file_close(void)
{
    if (file)
        (void)vnode_close(file, 1, ctx_kernel());
    file = 0;
}

/* ---- SDIO, no interrupts; every wait has an end ---- */
static uintptr_t sd;
static uint32_t fast;                   /* four data lines, 19.2 MHz; else one, 400 kHz */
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

/* n = 0: only a command; else n bytes between dma_at and the chip, from 512 on in whole blocks */
static uint32_t dma_at = DMA_PA;
static int sd_cmd(uint32_t index, uint32_t arg, uint32_t kind, uint32_t n, int write, uint32_t *answer)
{
    uint32_t blocks = n >> 9, limit = 3300u + (fast ? n >> 3 : n);
    uint32_t want = SD_CMD_END | (n ? SD_ALL_END : 0), got = 0, st, t0;
    wr8(sd + 0x2eu, 0x0eu);
    wr(sd + 0x30u, ~0u);
    wr(sd + 0x34u, want | SD_ERRORS);
    wr(sd + 0x38u, want | SD_ERRORS);   /* as in emmc.c; the line to the CPU is not enabled */
    if (n) {
        wr16(sd + 4u, (blocks ? 512u : n) | 0x7000u);
        wr16(sd + 6u, blocks ? blocks : 1u);
        wr(sd, dma_at);
    }
    wr(sd + 8u, arg);
    __asm__ volatile("dsb sy" ::: "memory");
    wr(sd + 0x0cu, (index << 8 | (n ? 0x20u : 0) | kind) << 16 | (n ? (write ? 1u : 0x11u) | (blocks > 1u ? 0x22u : 0) : 0));
    t0 = ticks();
    while ((got & want) != want) {
        uint32_t t = ticks() - t0;
        st = rd(sd + 0x30u);
        wr(sd + 0x30u, st);
        got |= st;
        if (st & SD_ERRORS || t > limit) {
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

/* n bytes between DMA_PA and a channel: whole blocks first, then the rest, as Linux does it */
static int sd_move(int write, uint32_t chan, uint32_t n)
{
    uint32_t done = 0, a, now;
    while (done < n) {
        now = n - done >= 512u ? (n - done) & ~511u : n - done;
        if (now > 511u * 512u)
            return -1;
        dma_at = DMA_PA + done;
        if (sd_cmd(53, CMD53(write, 1, chan + done, now >= 512u ? CMD53_BLOCKS | now >> 9 : now), R1, now, write, &a))
            return -1;
        if (a & 0xcb00u) {
            w[5] = a;
            return -1;
        }
        done += now;
    }
    return 0;
}

static int sd_clock(uint32_t hz)
{
    uint32_t i, div = wcn_div(96000000u, hz);
    wr16(sd + 0x2cu, 0);
    wr16(sd + 0x2cu, (div & 0x300u) >> 2 | (div & 0xffu) << 8 | 1u);
    for (i = 0; i < 20u && !(rd(sd + 0x2cu) & 2u); i++)
        iosleep(1);
    if (i == 20u)
        return -1;
    wr16(sd + 0x2cu, (rd(sd + 0x2cu) & 0xffffu) | 4u);
    iosleep(2);
    return 0;
}

#define CH_TO_CHIP   3u
#define CH_FROM_CHIP 12u                /* bit 4 of register 0x841 */

#define CH_SETTINGS  0u

/* One packet to the first program and the answer; 0 = came, six bytes in say.  data: at most 8 bytes; a data part
 * (command 2) is at DMA_PA + 8 already.  The memory at DMA_PA is strongly ordered: only whole, aligned words there. */
static uint8_t say[8];
static uint32_t sd_ask(uint32_t cmd, const uint8_t *data, uint32_t n)
{
    volatile uint32_t *dma = (volatile uint32_t *)DMA_PA;
    union { uint8_t b[16]; uint32_t w[4]; } p;
    uint32_t i;
    int32_t len = 0;
    int v = 0;
    for (i = 0; data && i < n && i < 8u; i++)
        p.b[8u + i] = data[i];
    i = n;
    n = wcn_packet(p.b, cmd, n);
    dma[0] = p.w[0];
    dma[1] = p.w[1];
    if (cmd != 2u) {
        dma[2] = p.w[2];
        if (i > 4u)
            dma[3] = p.w[3];
    }
    for (i = 0; i < 100u && (len = chan_len(CH_TO_CHIP)) < (int32_t)n; i++)
        iosleep(5);
    if (i == 100u)
        return 30u;
    if (sd_move(1, CH_TO_CHIP, n))
        return 31u;
    for (i = 0; i < 400u; i++) {
        v = reg(0, 0, 0x841u, 0);
        if (v >= 0 && v != 0xff && v & 0x10)
            break;
        if (i > 20u)
            iosleep(5);
    }
    if (i == 400u)
        return 32u;
    len = chan_len(CH_FROM_CHIP);
    if (len != 6)
        return 33u;
    if (sd_move(0, CH_FROM_CHIP, 6u))
        return 34u;
    p.w[0] = dma[0];
    p.w[1] = dma[1];
    for (i = 0; i < 6u; i++)
        say[i] = p.b[i];
    w[1] += 0x10000u;
    return 0;
}

static uint32_t ask_number(void)
{
    uint32_t e = sd_ask(12, 0, 0);
    if (e)
        return e;
    w[2] = (uint32_t)say[0] << 24 | (uint32_t)say[1] << 16 | (uint32_t)say[2] << 8 | say[3];
    return w[2] >> 8 == 0x2331u ? 0 : 35u;
}

static uint32_t sd_ask_ok(uint32_t cmd, const uint8_t *data, uint32_t n)
{
    uint32_t e = sd_ask(cmd, data, n);
    return e ? e : say[0] || say[1] != 0x80u ? 36u : 0;
}

/* four data lines and 19.2 MHz (below the 25 MHz that every card must take); back to slow if the chip's number does not come */
static uint32_t go_fast(void)
{
    int v = reg(0, 0, 7, 0);
    if (v < 0 || reg(1, 0, 7, ((uint32_t)v & ~3u) | 0x82u) < 0)
        return 37u;
    wr8(sd + 0x28u, 2u);
    fast = 1u;
    if (!sd_clock(24000000u) && !ask_number())
        return 0;
    fast = 0;
    sd_reset(6u);
    wr8(sd + 0x28u, 0);
    if (sd_clock(400000u) || reg(1, 0, 7, (uint32_t)v & ~3u) < 0)
        return 38u;
    return ask_number();
}

static uint32_t file_to_dma(uint32_t off, uint32_t n, uint32_t at)
{
    volatile uint32_t *d = (volatile uint32_t *)(DMA_PA + at);
    uint32_t i;
    for (; n; n -= sizeof(chunk), off += sizeof(chunk)) {
        if (file_read(off))
            return 43u;
        for (i = 0; i < 1024u; i++)
            *d++ = chunk[i];
    }
    return 0;
}

/* The chip says "ready" with one pulse of about 0.1 ms on GPIO 97 (bank 6, bit 1).  The bank remembers a rising edge in its raw
 * status even with the interrupt off; the line itself is watched as well. */
#define RDY_BANK 0x300u
#define RDY_BIT  2u
static uint32_t rdy_is;
static void ready_arm(void)
{
    uintptr_t b = gpio + RDY_BANK;
    rdy_is = rd(b + 0x0cu) & RDY_BIT;
    wr(b + 0x18u, rd(b + 0x18u) & ~RDY_BIT);    /* no interrupt */
    wr(b + 4u, rd(b + 4u) | RDY_BIT);
    wr(b + 8u, rd(b + 8u) & ~RDY_BIT);
    wr(b + 0x0cu, rd(b + 0x0cu) & ~RDY_BIT);    /* edge, */
    wr(b + 0x10u, rd(b + 0x10u) & ~RDY_BIT);    /* not both, */
    wr(b + 0x14u, rd(b + 0x14u) | RDY_BIT);     /* rising */
    wr(b + 0x24u, RDY_BIT);
}
static uint32_t ready_wait(uint32_t limit)
{
    uintptr_t b = gpio + RDY_BANK;
    uint32_t t0 = ticks(), t, seen = 0;
    do {
        t = ticks() - t0;
        seen = (rd(b) & RDY_BIT ? 1u : 0) | (rd(b + 0x1cu) & RDY_BIT ? 2u : 0);
        iosleep(1);                     /* the latch keeps the pulse (Run 189) */
    } while (!seen && t < limit);
    if ((w[1] & 0xffu) < 17u)           /* later this word has the faults */
        w[3] |= (t / 33u) << 16 | seen << 8;
    return seen;
}
static void ready_done(void)
{
    uintptr_t b = gpio + RDY_BANK;
    wr(b + 0x24u, RDY_BIT);
    wr(b + 0x0cu, rd(b + 0x0cu) | rdy_is);
}

/* ---- the main firmware's messages ---- */
#include "wcn_join.h"
#include "wcn_key.h"
static struct wcn_seen seen;
static uint32_t sent, sent_data;
static struct wcn_key key;
static uint32_t joins, again;
static uint32_t join_step, join_info;   /* for w[5] */

#include "wifi_net.h"

static uint32_t full_max, scan_near;    /* longest time without a free channel, ms; a search in the last 10 to 15 s */

#define TRAFFIC_OFF 0xca0u              /* 16 words in front of WIFI_SHARE_OFF */
static void show_traffic(void)
{
    volatile uint32_t *o = (volatile uint32_t *)(commpage_ptr + TRAFFIC_OFF);
    static uint32_t ok;
    uint32_t i;
    if (!commpage_ptr)
        return;
    for (i = 0; !ok && i < 16u; i++)
        if (o[i])
            return;                     /* in use after all */
    ok = 1;
    for (i = 1; i < 16u; i++)
        o[i] = ((const uint32_t *)&tr)[i];
    o[0] = 0x4a335754u;                 /* J3WT */
}

static uint32_t in_a_row, running, scans, faults, wakes, unasked, asked, when, scan_t0;
static void show_seen(void)
{
    if (running) {
        uint32_t lost = tx_lost + rx_lost;
        w[2] = linked_once ? (tx_all & 0xffffu) << 16 | (rx_all & 0xffffu) :
               (aps->n & 0xffu) << 24 | (seen.frames & 0xffu) << 16 | ((uint32_t)seen.best & 0xffffu);
        w[3] = net_state << 24 | (unknown_req & 0xffffu) << 8 | (faults > 255u ? 255u : faults);
        w[4] = (scans & 0xffu) << 24 | (asked_scan & 0xffu) << 16 | (joins & 15u) << 12 | (asked_join & 15u) << 8 |
               (again > 15u ? 15u : again) << 4 | (post_late & 15u);
        if (join_step)
            w[5] = join_step << 24 | (join_step == 0x50u ? (lost > 255u ? 255u : lost) << 8 | (kinds & 0xffu) : join_info & 0xffffu) << 8 | (seen.logins > 15u ? 15u : seen.logins) << 4 | (seen.login1 ? 1u : 0) |
                   (sent_data ? 2u : 0) | (seen.rsn[0] ? 4u : 0) | (seen.left ? 8u : 0);
        w[6] = (asked_ios & 0xffffu) << 16 | (given & 0xffffu);
        w[7] = (full_max > 0xffffu ? 0xffffu : full_max) | (wakes & 0x7fffu) << 17 | net_power << 16;
        publish();
        return;
    }
    w[2] = (seen.nets & 0xffu) << 24 | (seen.frames > 255u ? 255u : seen.frames) << 16 | ((uint32_t)seen.best & 0xffffu);
    w[3] = (when & 0xffffu) << 16 | (faults & 0xffu) << 8 | (wakes & 0xffu);
    w[4] = scans << 8 | (seen.other_first & 0xffu);
    w[6] = (w[6] & 0xff01u) | (seen.channels & 0xffffu) << 16 | (seen.open_ok ? 2u : 0) | (seen.scan_ok ? 4u : 0) | (seen.done ? 8u : 0) |
           (unasked ? 0x10u : 0) | (asked ? 0x20u : 0) | ((seen.open_ok | seen.scan_ok) & 0xffu ? 0x40u : 0);
    w[7] = (w[7] & 0xffffu) | (seen.messages > 255u ? 255u : seen.messages) << 24 | (seen.other_last & 0xffu) << 16;
    publish();
}

/* The chip sleeps when it can and then does not answer on SDIO.  As in Samsung's driver: wake line (GPIO 133, bit 5) high
 * until the chip answers on GPIO 97, then low; good for a while, after that again. */
#define WAKE_BIT 0x20u
#define DATA_BIT 0x10u                  /* GPIO 132: the chip has something to read */
#define WAKE_FOR (350u * 33u)
static uint32_t woke_at, woke;
static uint32_t wake(int now)
{
    uintptr_t b = gpio + RST_BANK;
    uint32_t i, k = 0;
    if (!now && woke && ticks() - woke_at < WAKE_FOR)
        return 1;
    for (i = 0; !k && i < 3u; i++) {
        wr(b, rd(b) & ~WAKE_BIT);
        iosleep(2);
        ready_arm();
        wr(b, rd(b) | WAKE_BIT);
        k = ready_wait(3300u);
        ready_done();
        wr(b, rd(b) & ~WAKE_BIT);
    }
    woke_at = ticks();
    woke = k;
    if (k)
        wakes++;
    return k;
}

/* one failed transfer: wake the chip and go on, at most 20 times; 0 = go on */
static int fault(void)
{
    if (!faults && scan_t0)
        when = (ticks() - scan_t0) / 33u;
    faults++;
    show_seen();
    iosleep(20);
    (void)wake(1);
    return ++in_a_row > 20u;
}

static uint32_t take(void);
/* one message block of len bytes into free channel c; goes out in pieces of MSG_TX; 0 = sent */
static uint32_t put_block(uint32_t c, const uint32_t *p, uint32_t len)
{
    volatile uint32_t *dma = (volatile uint32_t *)DMA_PA;
    uint32_t k, whole = (len + MSG_TX - 1u) & ~(MSG_TX - 1u);
    for (k = 0; k < whole / 4u; k++)
        dma[k] = k < len / 4u ? p[k] : 0;
    return sd_move(1, c, whole) ? 91u : 0;
}

/* commands and login frames: wait for a free channel.  The chip may need its memory emptied for that, so read meanwhile. */
static uint32_t send_block(const uint32_t *p, uint32_t len)
{
    uint32_t t0 = ticks(), e;
    int c, v;
    do {
        (void)wake(0);
        v = reg(0, 0, 0x840u, 0);
        if (v < 0 && fault())
            return 92u;
        c = wcn_free(v);
        if (c >= 0)
            return put_block((uint32_t)c, p, len);
        if (rd(gpio + RST_BANK) & DATA_BIT) {
            if ((e = take()) > 1u)
                return e;
            if (!e)
                continue;
        }
        iosleep(2);
    } while (ticks() - t0 < 3000u * 33u);
    return 90u;
}

static uint32_t send_msg(uint32_t cmd, const uint8_t *d, uint32_t n)
{
    uint32_t p[(MSG_HEAD + 4u + MSG_DATA) / 4u];
    return send_block(p, wcn_msg(p, cmd, d, n, sent++));
}

static uint32_t send_frame(const uint8_t *f, uint32_t n)
{
    uint32_t p[(MSG_HEAD + 40u + FRAME_MAX) / 4u], e;
    if (n > FRAME_MAX)
        return 0;
    e = send_block(p, wcn_data(p, f, n, sent++, sent_data));
    if (!e)
        sent_data++;
    return e;
}

/* iOS's frames to the chip; 0 = go on.  At most 8 in a row, and after the first only while the chip has nothing for us or 8
 * are waiting: one block from the chip can bring many frames, and iOS answers every second one (Run 207 lost 42).  It
 * never waits for a free channel: until Run 205 it did, 0.6 s for each frame and without reading, and with much data the chip
 * then lost the network. */
static uint32_t send_waiting(void)
{
    static uint32_t full, full_t0;
    uint32_t e, i, n, ms;
    int c, v;
    for (i = 0; i < 8u && tx->tail != tx->head; i++) {
        uint32_t t = tx->tail % TX_SLOTS;
        if (i && rd(gpio + RST_BANK) & DATA_BIT && tx->head - tx->tail < 8u)
            break;
        n = tx->slot[t].len;
        if (!n)
            break;                      /* being filled just now */
        __sync_synchronize();
        e = 0;
        if (n >= 14u && link_up) {
            (void)wake(0);
            v = reg(0, 0, 0x840u, 0);
            if (v < 0)
                return fault() ? 92u : 0;
            busy_at = ticks();
            c = wcn_free(v);
            if (c < 0) {
                if (!full) {
                    full = 1;
                    full_t0 = ticks();
                }
                ms = (ticks() - full_t0) / 33u;
                if (ms > full_max)
                    full_max = ms;
                if (ms < 2000u)
                    return 0;           /* the frame stays where it is */
                full = 0;
                tx_lost++;              /* too old by now */
                tr.tx_bad++;
            } else {
                full = 0;
                kinds |= wcn_kind(tx->slot[t].f, n) & 1u;
                ms = ticks();
                e = put_block((uint32_t)c, tx->block, wcn_data(tx->block, tx->slot[t].f, n, sent++, sent_data));
                tr.send_ticks += ticks() - ms;
                if (e) {
                    tx_lost++;
                    tr.tx_bad++;
                } else {
                    tr.tx_bytes += n;
                    sent_data++;
                    tx_all++;
                    in_a_row = 0;
                }
            }
        } else
            full = 0;
        tx->slot[t].len = 0;
        __sync_synchronize();
        tx->tail++;
        if (e && fault())
            return e;                   /* one lost frame does not matter, a silent chip does */
    }
    return 0;
}

/* one block from the chip, if it has one; 0 = taken, 1 = nothing or not readable just now, else the chip does not answer */
static uint32_t take(void)
{
    uint32_t c, t0 = ticks(), had = rx_all;
    int32_t len;
    int v;
    (void)wake(0);
    v = reg(0, 0, 0x841u, 0);
    if (v < 0 || v == 0xff)
        return fault() ? 92u : 1u;
    if (!v)
        return 1;
    if (!(rd(gpio + RST_BANK) & DATA_BIT))
        unasked++;
    else
        asked++;
    for (c = 0; !(v >> c & 1); c++)
        ;
    len = chan_len(8u + c);
    if (len < 0)
        return fault() ? 93u : 1u;
    if (len > 0x8000)
        return 93u;
    if (!len)
        return 1;
    if (sd_move(0, 8u + c, (uint32_t)len))
        return fault() ? 94u : 1u;
    in_a_row = 0;
    if (c < 2u) {
        lock();
        wcn_take(&seen, (const volatile uint32_t *)DMA_PA, (uint32_t)len);
        unlock();
        if (rx_all != had) {
            tr.blocks++;
            tr.read_ticks += ticks() - t0;
            if (rx_all - had > tr.most)
                tr.most = rx_all - had;
        }
    } else
        w[6] |= 0x100u << c;            /* the firmware's own log and the like: not looked at */
    if (!faults && scan_t0)
        when = (ticks() - scan_t0) / 33u;
    show_seen();
    return 0;
}

/* read what the chip has until *what is set or the time is over; with ms 0 only what is there now, at most for 20 ms */
static uint32_t listen(const uint32_t *what, uint32_t ms)
{
    int brief = !ms;
    uint32_t t0 = ticks(), quiet = t0, c;
    if (brief)
        ms = 20;
    while (!*what && ticks() - t0 < ms * 33u) {
        if (brief && !(rd(gpio + RST_BANK) & DATA_BIT))
            break;
        if (link_up && tx->tail != tx->head && (c = send_waiting()))
            return c;                   /* also during a scan, which takes seconds */
        if (rd(gpio + RST_BANK) & DATA_BIT)
            quiet = ticks();
        else if (ticks() - quiet < 100u * 33u) {
            iosleep(3);
            continue;
        }                               /* silent for 0.1 s: look without being asked, in case the line does not work */
        c = take();
        if (c > 1u)
            return c;
        if (c) {
            if (!(rd(gpio + RST_BANK) & DATA_BIT))
                quiet = ticks();
            iosleep(3);
        }
    }
    return *what ? 0 : 95u;
}

static uint32_t scan(void)
{
    static const uint8_t chans[18] = { 13, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0, 0, 0, 0 };     /* no name asked for */
    uint32_t e;
    lock();
    wcn_ap_older(aps);
    unlock();
    seen.done = seen.scan_ok = 0;
    scan_near = 3;
    if ((e = send_msg(MSG_SCAN, chans, sizeof(chans))))
        return e;
    e = listen(&seen.done, 4000u);
    if (e && e != 95u)
        return e;
    if (!e) {
        scans++;
        in_a_row = 0;
    }
    lock();
    wcn_ap_drop(aps);
    ap_next = 0;
    unlock();
    return 0;
}

/* one command and its answer; 0 = go on */
static uint32_t tell(uint32_t cmd, const uint8_t *d, uint32_t n, uint32_t ms)
{
    uint32_t e;
    seen.answer = 0;
    seen.cmd = cmd;
    if ((e = send_msg(cmd, d, n)) || (e = listen(&seen.answer, ms)))
        return e;
    if (seen.answer & 0xffu)            /* Samsung's driver goes on as well */
        join_info = cmd << 8 | (seen.answer & 0xffu);
    return 0;
}

/* away from the network, also after a failed try, so that the chip stops trying */
static uint32_t leave(void)
{
    static const uint8_t why[2] = { 3, 0 };                             /* reason: we leave */
    uint32_t e = tell(MSG_DISCONNECT, why, 2, 1000u), left = seen.left;
    if (!e || e == 95u) {               /* its report must not end the next try */
        seen.left = 0;
        e = listen(&seen.left, 200u);
        seen.left = left;
    }
    wcn_wipe(&key, sizeof(key));
    logins->n = 0;
    return e == 95u ? 0 : e;
}

/* what login frames have come: answer them, give the chip the keys; 0 = go on */
static uint32_t login(void)
{
    uint8_t out[FRAME_MAX], d[MSG_DATA], zero = 0;
    uint32_t e = 0, i, n, len = 0, what;
    for (i = 0; !e && i < logins->n; i++) {
        what = wcn_key(&key, logins->f[i], logins->len[i], out, &len);
        if (!what)
            continue;
        if ((e = send_frame(out, len)))
            break;
        join_step = what == KEY_SEND && !key.done ? 0x40u : join_step;
        if (what & (KEY_PAIR | KEY_GROUP))
            iosleep(20);                /* our answer goes out before the keys count */
        if (what & KEY_PAIR) {
            join_step = 0x41u;
            n = wcn_key_add(d, key.ap, 0, 0, key.ptk + 32, 16);
            if ((e = tell(MSG_KEY_ADD, d, n, 1500u)))
                break;
            join_step = 0x42u;
            if ((e = tell(MSG_KEY_USE, &zero, 1, 1500u)))
                break;
        }
        if (what & KEY_GROUP) {
            if (what & KEY_PAIR)
                join_step = 0x43u;
            n = wcn_key_add(d, 0, key.group_seq, key.group_id, key.group, key.group_len);
            if ((e = tell(MSG_KEY_ADD, d, n, 1500u)))
                break;
            if (what & KEY_PAIR)
                join_step = 0x50u;
            else
                kinds |= 0x20u;
        }
    }
    logins->n = 0;
    wcn_wipe(d, sizeof(d));
    return e;
}

/* Join the network that iOS asked for.  0 = go on, else the chip does not answer; join_step tells how far it came:
 * 2 to 6 = refused (wcn_join.h), 0x10 + command = no answer to it, 0x30 no result, 0x31 refused by the network, 0x32 joined but
 * no key message, 0x40 = our answer to the first one sent, no third one came (wrong password), 0x41 = third one fine, no
 * answer to the pair key, 0x42 to its use, 0x43 to the group key, 0x44 unknown kind of key message, 0x45 wrong signature,
 * 0x46 no group key in it, 0x47 cipher list was changed on the way, 0x50 = connected, 0x51 the network ended it, 0x52 iOS did. */
static uint32_t join(void)
{
    struct wcn_want t;
    uint8_t d[MSG_DATA], f[18];
    uint32_t e, i, n, cmd = 0, t0, asked_login = 0;
    lock();
    join_want = 0;
    join_step = wcn_want(&t, join_req, join_len);
    if (!join_step)
        join_step = wcn_find(&t, aps);
    wcn_wipe(&key, sizeof(key));
    for (i = 0; i < 32u; i++)
        key.pmk[i] = join_req[72u + i];
    wcn_wipe(join_req, sizeof(join_req));
    unlock();
    joins++;
    full_max = 0;
    seen.joined = seen.left = seen.logins = seen.login1 = sent_data = 0;
    seen.rsn[0] = 0;
    logins->n = 0;
    join_info = t.auth >> 16;
    if (join_step) {
        wcn_wipe(&key, sizeof(key));
        return 0;
    }
    join_info = 0;
    read_random(key.snonce, 32);
    for (i = 0; i < 6u; i++) {
        key.ap[i] = t.bssid[i];
        key.own[i] = mac[i];
    }
    for (i = 0; i < 66u; i++)
        key.want[i] = t.rsn[0] ? t.rsn[i] : 0;
    for (i = 0; (n = wcn_step(&t, i, &cmd, d)) != 0xffffu; i++) {
        join_step = 0x10u + cmd;
        if ((e = tell(cmd, d, n, 1500u)))
            return e == 95u ? leave() : e;
    }
    join_step = 0x30u;
    if ((e = listen(&seen.joined, 5000u)))
        return e == 95u ? leave() : e;
    if (seen.joined & 0xffu) {
        join_step = 0x31u;
        join_info = seen.joined & 0xffu;
        return leave();
    }
    join_step = 0x32u;
    /* our own cipher list goes into the answer exactly as the chip sent it; if it did not say: what we asked for */
    for (i = 0; i < 66u; i++)
        key.rsn[i] = seen.rsn[i];
    if (!seen.rsn[0]) {
        static const uint8_t own[22] = { 48, 20, 1, 0, 0, 0x0f, 0xac, CCMP, 1, 0, 0, 0x0f, 0xac, CCMP, 1, 0, 0, 0x0f, 0xac, 2, 0, 0 };
        for (i = 0; i < 22u; i++)
            key.rsn[i] = own[i];
        key.rsn[7] = t.group == TKIP ? 2 : 4;
    }
    for (t0 = ticks(); join_step != 0x50u && ticks() - t0 < 6000u * 33u;) {
        if ((e = listen(&logins->n, 100u)) && e != 95u)
            return e;
        if ((e = login()) && e != 95u)
            return e;
        if (e || seen.left || leave_want)
            break;
        if (!key.first && !asked_login && ticks() - t0 > 1500u * 33u) {
            asked_login = 1;            /* nothing yet: ask the network to begin */
            if ((e = send_frame(f, wcn_login_start(f, t.bssid, mac))))
                return e;
        }
    }
    if (join_step != 0x50u || seen.left) {
        if (key.bad && join_step < 0x41u)
            join_step = key.bad;
        if (seen.left)
            join_info = seen.left & 0xffffu;
        return leave();
    }
    wcn_wipe(key.pmk, sizeof(key.pmk));
    lock();
    wcn_wipe(cur, sizeof(*cur));
    for (n = 0; n < aps->n; n++) {
        for (i = 0; i < 6u && aps->ap[n].bssid[i] == t.bssid[i]; i++)
            ;
        if (i == 6u)
            *cur = aps->ap[n];
    }
    for (i = 0; i < 6u; i++)
        cur->bssid[i] = t.bssid[i];
    for (i = 0; i < 32u; i++)
        cur->ssid[i] = t.ssid[i];
    cur->ssid_len = t.ssid_len;
    cur->channel = t.channel;
    link_auth = t.auth >> 16;
    link_up = linked_once = 1;
    live = 0;
    kinds = 0;
    unlock();
    return 0;
}

/* the connection is over: tell iOS */
static void link_gone(uint32_t why)
{
    uint32_t was = link_up;
    lock();
    link_up = 0;
    unlock();
    if (!was)
        return;
    join_step = why;
    join_info = (seen.left & 0x7fffu) | (scan_near ? 0x8000u : 0);
    show_seen();
    post_80211(4);
    post_link(12);
}

/* from disp.c: the screen is off.  Then look less often for data (30 ms, but 1 ms for a while after some came) and for the signal. */
static volatile uint32_t dark;
void j3_wifi_dark(uint32_t d) { dark = d; }

/* Every 5 s while connected (30 s while dark): ask the chip for the signal, tell iOS when it changed by 2 dB or more, and at least every 30 s.  A chip that
 * gives no usable answer three times in a row is not asked again until the next connection. */
static uint32_t ask_signal(void)
{
    static uint32_t at, said_at, fails, of;
    static int32_t said;
    uint32_t e;
    int32_t now, d;
    if (of != joins) {                  /* another connection */
        of = joins;
        fails = 0;
        said = 0;
        at = ticks();                   /* first let iOS get its address */
    }
    if (!link_up || fails >= 3u || ticks() - at < (dark ? 30000u : 5000u) * 33u)
        return 0;
    at = ticks();
    seen.signal = 0;
    e = tell(MSG_SIGNAL, 0, 0, 200u);
    if (e && e != 95u)
        return e;
    now = seen.signal;
    if (e || !now) {
        fails++;
        return 0;
    }
    fails = 0;
    live = now;
    tr.signal = (uint32_t)now;
    d = now - said;
    if (link_up && (d > 1 || d < -1 || ticks() - said_at > 30000u * 33u)) {
        said = now;
        said_at = ticks();
        post_signal(now);
    }
    return 0;
}

/* what iOS wants, and what it has to be told again: it waits for these messages without a time limit (Run 201) */
static uint32_t serve(void)
{
    static uint32_t told;
    uint32_t e = 0, i;
    if (leave_want) {
        leave_want = 0;
        if (link_up) {
            seen.left = 0;
            e = leave();
            link_gone(0x52u);
        }
    } else if (join_want) {
        iosleep(30);                    /* wifid first has to wait for the answer */
        if (link_up) {
            e = leave();
            link_gone(0x52u);
        }
        if (!e && net_power)
            e = join();
        lock();
        if (!net_power)
            join_want = 0;
        if (!join_want) {               /* else iOS has asked again meanwhile: that one counts */
            join_result = link_up ? 1u : 9u;                            /* 9 = could not join */
            join_due = 20;
        }
        unlock();
        told = ticks();
        show_seen();
        post_80211(9);                  /* joining is over */
        if (link_up) {
            post_80211(3);              /* other network, connection there */
            post_80211(4);
            post_link(13);
        }
    } else if (scan_want) {
        scan_want = 0;
        iosleep(30);
        e = net_power ? scan() : 0;
        scan_due = 20;
        told = ticks();
        show_seen();
        post_80211(10);                 /* scan done */
    } else if ((join_due || scan_due) && ticks() - told > 1000u * 33u) {
        told = ticks();
        again++;
        i = join_due;                   /* iOS may set it to 0 at any time */
        if (i) {
            join_due = i - 1u;
            post_80211(9);
        } else if ((i = scan_due)) {
            scan_due = i - 1u;
            post_80211(10);
        }
    }
    return e;
}

/* the chip as iOS's Wi-Fi from here on; comes back only when the chip does not answer any more */
static uint32_t run(void)
{
    static const uint32_t never;
    uint8_t open[8] = { 1, 0 };         /* station, address */
    uint32_t e, i, shown = ticks(), told = shown;
    for (i = 0; i < 6u; i++)
        open[2 + i] = mac[i];
    wr(gpio + RST_BANK + 4u, rd(gpio + RST_BANK + 4u) | DATA_BIT);      /* readable */
    wr(gpio + RST_BANK + 8u, rd(gpio + RST_BANK + 8u) & ~DATA_BIT);     /* input */
    wr(gpio + RST_BANK + 0x28u, rd(gpio + RST_BANK + 0x28u) | DATA_BIT);
    seen.aps = aps;
    seen.login = logins;
    seen.data = en0_input;
    w[6] = 0;
    w[6] = wake(1) ? 1u : 0;            /* go on without it: the chip has only just started */
    step(18);
    if ((e = send_msg(MSG_OPEN, open, sizeof(open))))
        return e;
    if ((e = listen(&seen.open_ok, 8000u)))
        return e == 95u ? 96u : e;
    /* As Samsung's driver does right after opening: power saving.  Without an answer go on as until Run 227.  The upper half of
     * word 1 shows the answer from here on: 0x100 | its first byte (2 is right), or 0 for none. */
    e = tell(MSG_SETUP, wcn_may_sleep, sizeof(wcn_may_sleep), 1000u);
    if (e && e != 95u)
        return e;
    w[1] = (w[1] & 0xffffu) | (e ? 0 : seen.answer) << 16;
    join_info = 0;
    step(19);
    scan_t0 = ticks();
    if ((e = scan()))                   /* one of our own first, so that the list is there when iOS asks */
        return e;
    step(20);
    show_seen();
    if ((e = net_attach()))
        return e;
    running = 1;
    step(23);
    show_seen();
    for (;;) {
        e = serve();
        if (e)
            return e;
        if (logins->n && link_up) {     /* a new group key */
            e = login();
            e = e == 95u ? 0 : e;
        } else if (seen.left && link_up) {
            link_gone(0x51u);
            wcn_wipe(&key, sizeof(key));
        } else if (rd(gpio + RST_BANK) & DATA_BIT) {
            e = listen(&never, 0);
            e = e == 95u ? 0 : e;
            busy_at = ticks();
        } else if (link_up && tx->tail != tx->head) {
            iosleep(1);                 /* sent below; the chip may have no room yet */
            e = 0;
        } else {
            iosleep(!link_up ? 30u : ticks() - busy_at < 300u * 33u ? 1u : dark ? 30u : 10u);
            logins->n = 0;
            e = 0;
        }
        if (!e)
            e = send_waiting();
        if (!e)
            e = ask_signal();
        if (e)
            return e;
        if (ticks() - told > 500u * 33u) {
            told = ticks();
            show_traffic();
        }
        if (ticks() - shown > 5000u * 33u) {
            shown = ticks();
            if (scan_near)
                scan_near--;
            show_seen();
        }
    }
}

static uint32_t firmware(void)
{
    static const uint8_t at[8] = { 0, 0x10, 0, 0, 0, 0x0c, 0, 0 };      /* address 0x100000, length 0xc0000 */
    uint32_t i, off, e, t0 = ticks();
    int v;
    if ((e = sd_ask_ok(1, at, 8)))
        return e + 20u;
    step(13);
    for (off = 0; off < FW_LEN; off += FW_PART) {
        if ((e = file_to_dma(off, FW_PART, 8u)))
            return e;
        if ((e = sd_ask_ok(2, 0, FW_PART)))
            return e + 30u;
    }
    if ((e = sd_ask_ok(3, 0, 0)))
        return e + 40u;
    w[6] = ((ticks() - t0) / 33u) << 16;
    step(14);
    ready_arm();
    if ((e = sd_ask_ok(4, at, 4))) {
        ready_done();
        return e + 50u;
    }
    step(15);
    i = ready_wait(98304u);
    ready_done();
    if (!i)
        return 44u;
    step(16);
    iosleep(50);
    if ((e = file_to_dma(FW_LEN, RF_LEN, 0)))
        return e;
    if (sd_move(1, CH_SETTINGS, RF_LEN))
        return 45u;
    step(17);
    iosleep(1000);
    if ((v = reg(0, 0, 3, 0)) < 0)      /* still alive? */
        return 47u;
    if (!(v & 2))
        return 48u;
    if (file_read(FW_LEN + RF_LEN))
        return 49u;
    for (i = 0; i < 6u; i++)
        mac[i] = ((const uint8_t *)chunk)[i];
    file_close();
    return run();
}

static uint32_t sdio_part(void)
{
    uint32_t i, a = 0, rca, n;
    int v = 0;
    fast = 0;
    wr(sd + 0x38u, 0);
    wr(sd + 0x34u, 0);
    sd_reset(1u);
    wr(sd + 0x80u, 3u);
    wr(sd + 0x84u, 3u);
    wr(sd + 0x88u, 3u);
    wr8(sd + 0x28u, 0);                 /* one data line, simple DMA */
    wr16(sd + 0x3eu, 0);
    if (sd_clock(400000u))
        return 20u;
    iosleep(10);
    step(8);

    (void)sd_cmd(0, 0, 0, 0, 0, 0);
    for (i = 0; i < 20u && sd_cmd(5, 0, R4, 0, 0, &a); i++)
        iosleep(20);
    if (i == 20u)
        return 21u;
    n = a & 0x360080u;
    if (!n)
        return 22u;                     /* no voltage in common */
    for (i = 0; i < 50u; i++) {
        if (sd_cmd(5, n, R4, 0, 0, &a))
            return 23u;
        if (a >> 31)
            break;
        iosleep(10);
    }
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
    if (reg(1, 0, 0x110u, 0) < 0 || reg(1, 0, 0x111u, 2) < 0)                   /* its blocks: 512 bytes */
        return 29u;
    step(10);
    if ((a = ask_number()))
        return a;
    step(11);
    if ((a = go_fast()))
        return a;
    w[3] = fast;
    step(12);
    return firmware();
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
    uint32_t pd, vol, pa, aux_was, eb_was, clk_was, err = 0;
    uart = ml_io_map(UART_PA, 0x1000u);
    gpio = ml_io_map(GPIO_PA, 0x1000u);
    if (!apb || !ckg || !aon || !pin || !uart || !gpio || j3_pmic_map())
        return 1u;
    if (j3_pmic_read(PMIC_PD, &pd) || j3_pmic_read(PMIC_VDDCON, &vol) || j3_pmic_read(PMIC_VDDPA, &pa))
        return 2u;
    aux_was = rd(aon + 4u) & AUX0_EB;
    eb_was = rd(apb) & UART0_EB;
    clk_was = rd(ckg + UART0_CLK);
    step(2);
    if (!(pd & VDDCON_PD) || !(pd & VDDPA_PD))
        return 3u;                      /* on already: somebody else uses it */
    if ((pa & 0xffu) < 205u || (pa & 0xffu) > 215u) {
        w[5] = pa;
        return 7u;                      /* not 3.25 to 3.35 V */
    }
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
    wr(gpio + RST_BANK, rd(gpio + RST_BANK) & ~0x20u);          /* wake line low, as Samsung's driver starts */
    wr(gpio + RST_BANK + 4u, rd(gpio + RST_BANK + 4u) | 0x20u);
    wr(gpio + RST_BANK + 8u, rd(gpio + RST_BANK + 8u) | 0x20u);
    if (((vol & 0x3ffu) < VDDCON_1V6 || (vol & 0x3ffu) > VDDCON_TWRP) && j3_pmic_write(PMIC_VDDCON, (vol & ~0x3ffu) | VDDCON_1V6))
        err = 5u;
    if (!err && (j3_pmic_read(PMIC_PD, &pd) || j3_pmic_write(PMIC_PD, pd & ~VDDCON_PD)))
        err = 6u;
    if (!err && (j3_pmic_read(PMIC_PD, &pd) || j3_pmic_write(PMIC_PD, pd & ~VDDPA_PD)))
        err = 8u;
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
    /* off again, whatever happened; three tries, because the supplies must not stay on */
    wr(gpio + RST_BANK, rd(gpio + RST_BANK) & ~0x20u);
    reset_pin(0);
    for (vol = 0; vol < 3u; vol++) {
        if (!j3_pmic_read(PMIC_PD, &pd) && ((pd & (VDDCON_PD | VDDPA_PD)) == (VDDCON_PD | VDDPA_PD) || !j3_pmic_write(PMIC_PD, pd | VDDCON_PD | VDDPA_PD)))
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

extern uint32_t j3_mali_queued(void);     /* mali.c: jobs so far */
static void wifi_thread(void *arg, int r)
{
    uint32_t i, t0, err, drawn = 0;
    (void)arg; (void)r;
    /* Until Run 226 two minutes.  Now 10 s after iOS has drawn its first picture (mali.c): the system's files are there, and wifid,
     * which launchd starts together with SpringBoard, still finds the interface arriving later, as it always has. */
    for (i = 0; i < 1200u && drawn < 100u; i++) {
        if (!(net_state & 0x10u))
            give_host_id();             /* as soon as the storage chip has been asked for its number */
        drawn += drawn || j3_mali_queued();
        iosleep(100);
    }
    step(1);
    t0 = ticks();
    err = net_memory() ? 39u : file_open();     /* before the chip is touched */
    if (!err)
        err = try_it();
    file_close();
    /* the chip is off: iOS gets empty lists */
    if (aps) {
        lock();
        aps->n = 0;
        unlock();
    }
    w[1] |= err << 8;
    w[7] = (w[7] & ~0xffffu) | (((ticks() - t0) / 33u) & 0xffffu);
    publish();
    for (;;) {
        iosleep(running ? 100u : 3600000u);
        link_gone(0x51u);
        if (join_want || join_due) {
            i = join_due;
            join_due = join_want ? 20u : i ? i - 1u : 0;
            join_want = 0;
            join_result = 9;
            post_80211(9);
        }
        if (scan_want) {
            scan_want = 0;
            post_80211(10);
        }
    }
}

void j3_wifi_start(void)
{
    static void *th;
    if (!th)
        (void)thread_start(wifi_thread, 0, &th);
}
#endif
