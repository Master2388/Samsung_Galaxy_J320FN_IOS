/*
 * The speaker without iOS: order and values as in Samsung's kernel (GPL-2.0, sound/soc/sprd: sprd-codec.c, sprd-audio-power.c, vbc.c,
 * __sprd_audio_sc8835l.h), checked against the registers read while that driver played in TWRP (docs/SOUND.md).
 * Needs SND_RD(reg, &v) and SND_WR(reg, v) for the power chip, 0 if it worked, and SND_WAIT(ms).
 */
#define SND_SAMPLES 22080u              /* half a second at 44.1 kHz, 138 blocks of 160 */
#define SND_PEAK    8000                /* 12 dB below full: the level that was heard in TWRP; do not raise */
#define SND_QUIET   800u                /* silence at the end: the mixer repeats its last blocks when no more data comes */
#define A(r)        (0x600u + (r))      /* codec, analog half */
#define G(r)        (0x800u + (r))      /* power chip, general */

struct snd_step { uint16_t reg, mask, val, ms; };

static const struct snd_step snd_supply[] = {
    { G(0x00), 1u << 4, 1u << 4, 0 },   /* the audio part's registers */
    { G(0xa4), 0xffff, 0, 0 },          /* its supplies do not follow the phone's sleep */
    { G(0x0c), 7u << 9, 7u << 9, 1 },   /* reset */
    { G(0x0c), 7u << 9, 0, 1 },
    { A(0x00), 1u << 9, 1u << 9, 1 },   /* VB */
    { A(0x04), 1u << 15, 1u << 15, 1 }, /* reference */
    { A(0x04), 1u << 14, 1u << 14, 1 }, /* its current */
    { A(0x04), 1u << 13, 1u << 13, 0 }, /* common voltage */
    { A(0x08), 7u << 13, 5u << 13, 2 }, /* 3.3 V */
    { A(0x04), 1u << 12, 1u << 12, 1 },
    { A(0x00), 1u << 8, 1u << 8, 5 },   /* VBO */
    { G(0x04), 3u, 3u, 0 },             /* clocks: 6.5 MHz and the link between the chips */
    { G(0xfc), 1u << 1, 1u << 1, 0 },
    { G(0x08), 1u << 4, 1u << 4, 0 },
    { G(0xe8), 1u << 8, 1u << 8, 1 },   /* crystal */
};
static const struct snd_step snd_path[] = {
    { A(0x5c), 0xff06, 0xee06, 0 },     /* currents for this revision of the chip */
    { A(0x04), 0x0c01, 0x0c01, 0 },
    { A(0x24), 1u << 12, 1u << 12, 0 },
    { A(0x00), 1u << 4, 1u << 4, 0 },
    { A(0x1c), 1u << 11, 1u << 11, 0 }, /* converter clock, driver clock */
    { A(0x1c), 1u << 8, 1u << 8, 0 },
    { A(0x8c), 1u << 9, 1u << 9, 0 },   /* data for the left converter */
    { A(0x44), 7u << 13, 2u << 13, 0 }, /* -2.5 dB, as Samsung */
    { A(0x24), 1u << 15, 1u << 15, 0 }, /* left converter */
    { A(0x24), 0x01b8, 1u << 4, 0 },    /* output for the speaker; headphones, earpiece and the other output off */
    { A(0x34), 0xff00, 1u << 13, 0 },   /* fed by the left converter only */
    { A(0x48), 0xf000, 10u << 12, 0 },  /* +6 dB, Samsung's default; +3 dB in Runs 239 and 240 */
    { A(0x0c), 7u << 11, 0, 0 },        /* amplifier: current, 3.6 V, off above 4.35 V */
    { A(0x0c), 7u << 8, 7u << 8, 0 },
    { A(0x14), 7u << 13, 7u << 13, 0 },
    { A(0x00), 1u << 11, 1u << 11, 0 },
    { A(0x2c), 0xf000, 1u << 13, 0 },   /* class AB */
    { A(0x00), 1u << 14, 0, 0 },
    { A(0x00), 1u << 15, 1u << 15, 20 },/* against a pop */
};
static const struct snd_step snd_amp_on[] = { { A(0x00), 1u << 13, 1u << 13, 2 } };
static const struct snd_step snd_off[] = {
    { A(0x00), 1u << 13, 0, 2 },        /* the amplifier first */
    { A(0x00), 1u << 15, 0, 0 },
    { A(0x48), 0xf000, 0, 0 },
    { A(0x34), 0xff00, 0, 0 },
    { A(0x24), 1u << 15 | 1u << 4, 0, 0 },
    { A(0x8c), 1u << 9, 0, 0 },
    { A(0x1c), 1u << 11 | 1u << 8, 0, 0 },
    { A(0x00), 1u << 11 | 1u << 8, 0, 20 },
    { A(0x04), 1u << 12, 0, 0 },
    { A(0x04), 1u << 13, 0, 0 },
    { A(0x04), 1u << 14, 0, 0 },
    { A(0x04), 1u << 15, 0, 0 },
    { A(0x00), 1u << 9, 0, 0 },
    { G(0x04), 3u, 0, 0 },              /* the crystal stays on: other parts use it */
    { G(0x08), 1u << 4, 0, 0 },
    { G(0x00), 1u << 4, 0, 0 },
};
#define SND_N(t) (sizeof(t) / sizeof((t)[0]))

/* number of steps that did not work; stop = end at the first one */
static uint32_t snd_run(const struct snd_step *s, uint32_t n, int stop)
{
    uint32_t i, k, v = 0, bad = 0;
    for (i = 0; i < n; i++) {
        for (k = 0; k < 3u; k++)
            if (!SND_RD(s[i].reg, &v) && ((v & s[i].mask) == s[i].val ||
                (!SND_WR(s[i].reg, (v & ~(uint32_t)s[i].mask) | s[i].val))))
                break;
        if (k == 3u) {
            bad++;
            if (stop)
                break;
        }
        if (s[i].ms)
            SND_WAIT(s[i].ms);
    }
    return bad;
}

/* 1 kHz, one value for both sides, two in a word; soft at both ends (10 ms) */
static void snd_tone(volatile uint32_t *out)
{
    const int64_t c2 = 2125724211;      /* 2 cos(w), Q30 */
    int64_t a = 0, b = 74445917, t;     /* sin(0), sin(w): peak 8000, Q16 */
    uint32_t i, half = 0, end = SND_SAMPLES - SND_QUIET;
    for (i = 0; i < SND_SAMPLES; i++) {
        int32_t v = (int32_t)((a + 0x8000) >> 16);
        if (i % 441u == 440u) {         /* exactly 10 waves: start again, so that errors do not add up */
            a = 0;
            b = 74445917;
        } else {
            t = ((c2 * b) >> 30) - a;
            a = b;
            b = t;
        }
        if (i >= end)
            v = 0;
        else if (i < 512u)
            v = v * (int32_t)i / 512;
        else if (end - i < 512u)
            v = v * (int32_t)(end - i) / 512;
        if (i & 1u)
            out[i >> 1] = half | (uint32_t)v << 16;
        else
            half = (uint32_t)v & 0xffffu;
    }
}

/*
 * iOS's sound (Run 237): a ring that the DMA plays without end.  All counts are samples, one channel, two in a word; the memory is not cached and
 * takes whole words only.  What was played is wiped, so that nothing is heard twice when no more data comes.
 */
/* Full scale from iOS becomes this (Run 239; 16000 in Run 238 was clean but too quiet), with the speaker's gain at +6 dB (step 10, Run 241).
 * That is the default in Samsung's tiny_hw.xml for this phone; not more, because of the speaker. */
#define IOS_PEAK   32767
#define RING_LEN   20480u               /* 0.46 s, 128 blocks of 160 */
#define RING_GAP   2048u                /* silence before the first sound, and after a hole */
#define RING_LOW   1536u                /* the two clocks differ a little: below LOW a pair is played twice, above HIGH one is left out */
#define RING_HIGH  8192u
#define RING_ROOM  4096u                /* stays free: played, but maybe not wiped yet */
struct snd_ring { volatile uint32_t *buf; uint32_t play, put, lead, dirty, holes, lost, nudged; };

static void ring_reset(struct snd_ring *r, volatile uint32_t *buf)
{
    uint32_t i;
    for (i = 0; i < RING_LEN / 2u; i++)
        buf[i] = 0;
    r->buf = buf;
    r->play = r->dirty = r->holes = r->lost = r->nudged = 0;
    r->put = r->lead = RING_GAP;
}

/* at = where the DMA reads now */
static void ring_track(struct snd_ring *r, uint32_t at)
{
    uint32_t d, i;
    if (at > RING_LEN)
        return;
    at = at == RING_LEN ? 0 : at & ~1u;
    d = (at + RING_LEN - r->play) % RING_LEN;
    r->dirty += d;
    if (r->dirty > RING_LEN)
        r->dirty = RING_LEN;
    r->play = at;
    if (d >= r->lead) {                 /* everything played */
        r->lead = 0;
        r->put = at;
    } else {
        r->lead -= d;
    }
    for (i = (at + RING_LEN - r->dirty) % RING_LEN; r->dirty; r->dirty -= 2u) {
        r->buf[i >> 1] = 0;
        i = (i + 2u) % RING_LEN;
    }
}

/* n = even.  The level is limited here, for everybody: full scale becomes IOS_PEAK. */
static uint32_t ring_level(const int16_t *s)
{
    int32_t a = s[0] * IOS_PEAK / 32768, b = s[1] * IOS_PEAK / 32768;
    return ((uint32_t)a & 0xffffu) | (uint32_t)b << 16;
}
static int ring_put(struct snd_ring *r, const int16_t *s, uint32_t n)
{
    uint32_t i;
    if (!r->lead) {
        r->holes++;
        r->lead = RING_GAP;
        r->put = (r->play + RING_GAP) % RING_LEN;
    }
    if (n & 1u || r->lead + n + 2u > RING_LEN - RING_ROOM) {
        r->lost++;
        return -1;
    }
    if (n > 2u && r->lead > RING_HIGH) {
        n -= 2u;
        r->nudged++;
    }
    for (i = 0; i < n; i += 2u) {
        r->buf[r->put >> 1] = ring_level(s + i);
        r->put = (r->put + 2u) % RING_LEN;
    }
    if (n && r->lead < RING_LOW) {
        r->buf[r->put >> 1] = ring_level(s + n - 2u);
        r->put = (r->put + 2u) % RING_LEN;
        n += 2u;
        r->nudged++;
    }
    r->lead += n;
    return 0;
}
