/*
 * Speaker.  Run 231: one beep of half a second from our own kernel, a second after the motor's test buzz.  No interrupts: two DMA channels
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

/*
 * Result for the log.  Bits 0-3: 0 all steps done, 1 no registers, 2 supplies, 3 main chip, 4 way to the speaker, 5 amplifier.
 * Bit 4: steps for switching off failed.  Bit 5: the mixer's counter ran.  Bits 6, 7: left, right channel took all samples.
 */
uint32_t j3_sound_beep(void)
{
    uint32_t r = 0, i, c;
    if (!aon) aon = ml_io_map(AON_PA, 0x4000u);
    if (!ahb) ahb = ml_io_map(AHB_PA, 0x3000u);
    if (!dma) dma = ml_io_map(DMA_PA, 0x4000u);
    if (!dig) dig = ml_io_map(DIG_PA, 0x1000u);
    if (!vbc) vbc = ml_io_map(VBC_PA, 0x1000u);
    if (!aon || !ahb || !dma || !dig || !vbc)
        return 1u;
    snd_tone((volatile uint32_t *)BUF_PA);
    playing = 1;
    if (snd_run(snd_supply, SND_N(snd_supply), 1))
        r = 2u;
    else if (main_on())
        r = 3u;
    else if (snd_run(snd_path, SND_N(snd_path), 1))
        r = 4u;
    else if (snd_run(snd_amp_on, SND_N(snd_amp_on), 1))
        r = 5u;
    else {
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
    if (snd_run(snd_off, SND_N(snd_off), 0))
        r |= 1u << 4;
    playing = 0;
    if ((r & 0xfu) == 0)
        data_off();
    if ((r & 0xfu) != 2u) {
        if ((rd(aon) & (EB_AUD | EB_VBC)) == (EB_AUD | EB_VBC))
            upd(dig, 1u, 0);
        wr(aon + REG_CLR, EB_AUD | EB_VBC);
    }
    return r;
}

/* before a restart or power-off: the power chip keeps its settings */
void j3_sound_stop(void)
{
    uint32_t v;
    if (playing && !j3_pmic_read(0x600u, &v) && v & 1u << 13)
        (void)j3_pmic_write(0x600u, v & ~(1u << 13));
}
