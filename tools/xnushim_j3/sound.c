/*
 * Speaker.  iOS's sound since Run 237, at the end of this file.  Run 231: one beep of half a second from our own kernel, a second after the motor's test buzz.  No interrupts: two DMA channels
 * each take one block of samples to the mixer (left, right), and everything is switched off again.
 */
#include <stdint.h>
extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern int j3_pmic_write(uint32_t off, uint32_t v);
#define ml_io_map     ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
#define iosleep       ((void (*)(uint32_t))0x80328fd1)
#define SND_RD   j3_pmic_read
#define SND_WR   j3_pmic_write
#define SND_WAIT iosleep
#include "sound.h"

#define AON_PA   0x402e0000u
#define AHB_PA   0x20e00000u
#define DMA_PA   0x20100000u
#define DIG_PA   0x40000000u            /* codec, digital half */
#define VBC_PA   0x40020000u            /* mixer */
#define BUF_PA   0x9fea0000u            /* uncached 1 MiB section at 0x9fe00000: emmc.c has the first 32 KiB, wifi.c from +0x40000 */
#define REG_SET  0x1000u                /* write-one-to-set and -clear aliases */
#define REG_CLR  0x2000u
#define EB_VBC   (1u << 19)             /* AON + 0 */
#define EB_AUD   (1u << 18 | 1u << 17)
#define RST_VBC  (1u << 20)             /* AON + 8 */
#define RST_AUD  (1u << 19 | 1u << 18)
#define VBC_WHO  0x000ffff0u            /* AON + 0x20: which processor gets the mixer; 0 = this one */
#define DMA_EB   (1u << 5)              /* AHB + 0 */
#define CH       24u                    /* the first of the channels with all registers; 24 left, 25 right */
#define UID_DA0  29u

static uintptr_t aon, ahb, dma, dig, vbc;
static uint32_t dma_was;
static volatile uint32_t playing;

static uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; __asm__ volatile("dsb" ::: "memory"); }
static void upd(uintptr_t a, uint32_t mask, uint32_t val) { wr(a, (rd(a) & ~mask) | val); }
static uintptr_t chan(uint32_t i) { return dma + 0x1000u + 0x40u * (CH + i); }

/* main chip on; nothing is read before its clock is on */
static int main_on(void)
{
    uint32_t i, k;
    wr(aon + REG_SET, EB_AUD | EB_VBC);
    if ((rd(aon) & (EB_AUD | EB_VBC)) != (EB_AUD | EB_VBC))
        return -1;
    upd(aon + 0x18u, 1u, 1u);           /* 26 MHz for the codec */
    upd(aon + 0x20u, VBC_WHO, 0);
    if (rd(aon + 0x3018u) & 1u << 6)    /* this processor may write to the mixer */
        upd(aon + 0x3018u, 1u << 6, 0);
    wr(aon + 8u + REG_SET, RST_VBC | RST_AUD);
    iosleep(1);
    wr(aon + 8u + REG_CLR, RST_VBC | RST_AUD);
    iosleep(1);
    upd(dig + 0x0cu, 1u << 15 | 0xfu, 2u);      /* 44.1 kHz, no mute */
    wr(dig + 0x38u, 0x9999u);
    wr(dig + 0x3cu, 1u);
    upd(vbc + 0x10u, 0xff00u, 159u << 8);       /* blocks of 160 */
    upd(vbc + 0x3cu, 1u << 14, 1u << 14);
    upd(vbc + 0x48u, 1u << 10 | 1u << 11 | 1u << 12, 0);        /* no equalizer: its values are not set */
    upd(vbc + 0xc8u, 3u, 3u);
    upd(vbc + 0x18u, 1u << 10, 1u << 10);       /* silence in both buffers */
    for (i = 0; i < 2u; i++) {
        upd(vbc + 0x18u, 1u << 9, (1u - i) << 9);
        for (k = 0; k < 160u; k++) {
            wr(vbc, 0);
            wr(vbc + 4u, 0);
        }
    }
    upd(vbc + 0x18u, 1u << 10, 0);
    upd(dig, 1u, 1u);                           /* left converter */
    return 0;
}

static void data_on(void)
{
    uint32_t i;
    dma_was = rd(ahb) & DMA_EB;
    wr(ahb + REG_SET, DMA_EB);
    for (i = 0; i < 2u; i++) {
        uintptr_t c = chan(i);
        wr(c, 0);
        wr(c + 0x04u, 0);
        wr(c + 0x08u, 1u << 12);                /* priority, no list */
        wr(c + 0x0cu, 0);                       /* no interrupts */
        wr(c + 0x10u, BUF_PA);
        wr(c + 0x14u, VBC_PA + 4u * i);
        wr(c + 0x18u, 1u << 30 | 1u << 28 | 1u << 21 | 1u << 20 | 320u);     /* 16 bit; the target stays; 160 samples a request */
        wr(c + 0x1cu, SND_SAMPLES * 2u);
        wr(c + 0x20u, SND_SAMPLES * 2u);
        wr(c + 0x24u, 2u);
        wr(c + 0x28u, 0);
        wr(c + 0x2cu, 0);
        wr(c + 0x30u, 0);
        wr(c + 0x34u, 0);
        wr(c + 0x38u, 0);
        wr(c + 0x3cu, 0);
        wr(dma + 0x2000u + 4u * (UID_DA0 + i - 1u), CH + i + 1u);
        wr(c + 0x08u, 1u << 12 | 1u);
    }
    upd(vbc + 0x18u, 3u << 13 | 1u << 15, 3u << 13 | 1u << 15);
}

static void data_off(void)
{
    uint32_t i, k;
    upd(vbc + 0x18u, 3u << 13 | 1u << 15, 0);
    for (i = 0; i < 2u; i++) {
        uintptr_t c = chan(i);
        wr(dma + 0x2000u + 4u * (UID_DA0 + i - 1u), 0);
        if (rd(c + 0x08u) & 1u) {
            wr(c, 1u);
            for (k = 0; k < 20u && !(rd(c) & 1u << 16); k++)
                iosleep(1);
            wr(c + 0x08u, 0);
            wr(c, 0);
        }
    }
    if (!dma_was)
        wr(ahb + REG_CLR, DMA_EB);
}

/* 0 = on, amplifier too; else the part that failed: 1 no registers, 2 supplies, 3 main chip, 4 way to the speaker, 5 amplifier */
static uint32_t power_on(void)
{
    if (!aon) aon = ml_io_map(AON_PA, 0x4000u);
    if (!ahb) ahb = ml_io_map(AHB_PA, 0x3000u);
    if (!dma) dma = ml_io_map(DMA_PA, 0x4000u);
    if (!dig) dig = ml_io_map(DIG_PA, 0x1000u);
    if (!vbc) vbc = ml_io_map(VBC_PA, 0x1000u);
    if (!aon || !ahb || !dma || !dig || !vbc)
        return 1u;
    playing = 1;
    if (snd_run(snd_supply, SND_N(snd_supply), 1))
        return 2u;
    if (main_on())
        return 3u;
    if (snd_run(snd_path, SND_N(snd_path), 1))
        return 4u;
    return snd_run(snd_amp_on, SND_N(snd_amp_on), 1) ? 5u : 0;
}

/* r = what power_on said; 0 = every step worked */
static uint32_t power_off(uint32_t r)
{
    uint32_t bad;
    if (r == 1u)
        return 0;
    bad = snd_run(snd_off, SND_N(snd_off), 0);
    playing = 0;
    if (!r)
        data_off();
    if (r != 2u) {
        if ((rd(aon) & (EB_AUD | EB_VBC)) == (EB_AUD | EB_VBC))
            upd(dig, 1u, 0);
        wr(aon + REG_CLR, EB_AUD | EB_VBC);
    }
    return bad;
}

/*
 * Result for the log.  Bits 0-3: power_on.  Bit 4: steps for switching off failed.  Bit 5: the mixer's counter ran.
 * Bits 6, 7: left, right channel took all samples.
 */
uint32_t j3_sound_beep(void)
{
    uint32_t r, i, c;
    snd_tone((volatile uint32_t *)BUF_PA);
    r = power_on();
    if (!r) {
        data_on();
        c = rd(vbc + 0x20u);
        for (i = 0; i < 60u; i++) {             /* 0.6 s: the tone and a little more */
            iosleep(10);
            if (rd(vbc + 0x20u) != c)
                r |= 1u << 5;
        }
        for (i = 0; i < 2u; i++)                /* the address moves on, or the channel has switched itself off */
            if (rd(chan(i) + 0x10u) >= BUF_PA + SND_SAMPLES * 2u - 640u || !(rd(chan(i) + 0x08u) & 1u))
                r |= 1u << (6u + i);
    }
    if (power_off(r & 0xfu))
        r |= 1u << 4;
    return r;
}

/*
 * iOS's sound (Run 237).  The plug-in J3Codec in mediaserverd gives pieces of samples with a call of the graphics service (mali.c,
 * selector 53).  The hardware is switched on and off by a thread of its own, because that takes time and the plug-in may not wait.
 */
#define iolock_alloc  ((void *(*)(void))0x8032969d)
#define iolock_mach   ((void *(*)(void *))0x80329749)
#define mtx_lock      ((void (*)(void *))0x800c2ae9)
#define mtx_unlock    ((void (*)(void *))0x800c2b79)
#define mtx_sleep     ((int (*)(void *, uint32_t, void *, uint32_t))0x80026db9)
#define wakeup        ((int (*)(void *, int, int))0x8002ca11)
#define thread_start  ((int (*)(void (*)(void *, int), void *, void **))0x80042c15)
#define NODE_PA       (BUF_PA + 0xa000u)        /* behind the ring: the DMA's list, two pieces for each side that point at each other */
#define TICK_MS       20u
#define QUIET_OFF     75u                       /* 1.5 s without data: off */
#define MAX_FAILS     3u
_Static_assert(RING_LEN * 2u <= 0xa000u && RING_LEN % 320u == 0, "ring");

enum { OFF, STARTING, ON, STOPPING };
static struct snd_ring ring;
static void *lock;
static volatile uint32_t state, want, quiet, fails, last_err, starts;

/* As Samsung's driver: the channel itself only knows where the list is. */
static void ring_on(void)
{
    uint32_t i, k, m;
    dma_was = rd(ahb) & DMA_EB;
    wr(ahb + REG_SET, DMA_EB);
    for (i = 0; i < 2u; i++) {
        uintptr_t c = chan(i);
        for (k = 0; k < 2u; k++) {
            volatile uint32_t *n = (volatile uint32_t *)(NODE_PA + (i * 2u + k) * 0x40u);
            for (m = 0; m < 16u; m++)
                n[m] = 0;
            n[2] = 1u << 12 | 1u << 4;
            n[4] = BUF_PA + k * RING_LEN;       /* half of the ring, in bytes */
            n[5] = VBC_PA + 4u * i;
            n[6] = 1u << 30 | 1u << 28 | 1u << 21 | 1u << 20 | 320u;
            n[7] = RING_LEN;
            n[8] = RING_LEN;
            n[9] = 2u;
            n[12] = NODE_PA + (i * 2u + (k ^ 1u)) * 0x40u + 0x10u;
        }
        for (m = 0; m < 0x40u; m += 4u)
            wr(c + m, 0);
        wr(c + 0x08u, 1u << 12 | 1u << 4);
        wr(c + 0x10u, BUF_PA);
        wr(c + 0x14u, VBC_PA + 4u * i);
        wr(c + 0x30u, NODE_PA + i * 0x80u + 0x10u);
        wr(dma + 0x2000u + 4u * (UID_DA0 + i - 1u), CH + i + 1u);
        wr(c + 0x08u, 1u << 12 | 1u << 4 | 1u);
    }
    upd(vbc + 0x18u, 3u << 13 | 1u << 15, 3u << 13 | 1u << 15);
}

static void speaker(void *arg, int x)
{
    uint32_t r;
    (void)arg; (void)x;
    mtx_lock(lock);
    for (;;) {
        while (!want)
            mtx_sleep(lock, 0, (void *)&want, 0);
        want = quiet = 0;
        ring_reset(&ring, (volatile uint32_t *)BUF_PA);
        state = STARTING;
        starts++;
        mtx_unlock(lock);
        r = power_on();
        mtx_lock(lock);
        if (r) {
            last_err = r;
            fails++;
        } else {
            ring_on();
            state = ON;
            while (quiet++ < QUIET_OFF) {
                mtx_unlock(lock);
                iosleep(TICK_MS);
                mtx_lock(lock);
                ring_track(&ring, (rd(chan(0) + 0x10u) - BUF_PA) / 2u);
            }
        }
        state = STOPPING;
        mtx_unlock(lock);
        if (power_off(r))
            last_err |= 1u << 4;
        mtx_lock(lock);
        state = OFF;
    }
}

/* op: 0 iOS stops playing, 1 it starts, 2 samples.  out (4): state and errors, samples ahead, holes and lost pieces, starts and corrections. */
int j3_sound_call(uint32_t op, const int16_t *pcm, uint32_t bytes, uint64_t *out)
{
    static void *th;
    int e = 0;
    if (!lock) {
        void *l = op == 1u ? iolock_alloc() : 0;
        if (!l)
            return -1;
        lock = iolock_mach(l);
        if (thread_start(speaker, 0, &th)) {
            fails = MAX_FAILS;
            last_err = 0xfu;
        }
    }
    mtx_lock(lock);
    if (!op) {
        if (quiet < QUIET_OFF - 25u)
            quiet = QUIET_OFF - 25u;            /* what is in the ring is still played */
    } else if (fails < MAX_FAILS) {
        quiet = 0;
        if (state == OFF || state == STOPPING) {
            want = 1;
            wakeup((void *)&want, 0, 0);
        } else if (op == 2u) {
            if (state == ON)
                ring_track(&ring, (rd(chan(0) + 0x10u) - BUF_PA) / 2u);
            e = ring_put(&ring, pcm, bytes / 2u);
        }
    } else {
        e = -1;
    }
    if (out) {
        out[0] = state | last_err << 8 | fails << 16;
        out[1] = ring.lead;
        out[2] = ring.holes << 16 | (ring.lost & 0xffffu);
        out[3] = starts << 16 | (ring.nudged & 0xffffu);
    }
    mtx_unlock(lock);
    return e;
}

/* before a restart or power-off: the power chip keeps its settings */
void j3_sound_stop(void)
{
    uint32_t v;
    if (playing && !j3_pmic_read(0x600u, &v) && v & 1u << 13)
        (void)j3_pmic_write(0x600u, v & ~(1u << 13));
}
