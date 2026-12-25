/* What our sound device answers (j3codec.c, tests/codec_test.c).  The questions are CoreAudio's (four letters), the answers those of a device with
 * a stream of 16 bit stereo at 44100 Hz to the speaker and one from the microphone; Apple's own dummy device (NullHALPlugin) shows which ones are
 * needed.  iOS refuses a "Codec" without an input (Run 233) and finds the microphone by the source name imic.
 * The user provides cc_text(which) = a new CFString: 0 name, 1 maker, 2 UID, 3 speaker, 4 microphone, 5 the plug-in's folder. */
#include <stdint.h>
#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
#define CC_UNKNOWN CC('w', 'h', 'o', '?')
#define CC_SIZE    CC('!', 's', 'i', 'z')
#define CC_OBJECT  CC('!', 'o', 'b', 'j')
#define CC_OUT     CC('o', 'u', 't', 'p')
#define CC_IN      CC('i', 'n', 'p', 't')
#define CC_GLOBAL  CC('g', 'l', 'o', 'b')
#define CC_SPEAKER CC('i', 's', 'p', 'k')
#define CC_MIC     CC('i', 'm', 'i', 'c')
#define CC_RATE    44100u
#define CC_PERIOD  11025u               /* the clock gives a point every quarter of a second */
#define CC_FRAMES  4096u                /* most that iOS may hand over at once */
struct cc_addr { uint32_t what, scope, element; };
struct cc_names { const void *in; uint32_t in_size; const void **out; uint32_t out_size; };
static struct { uint32_t running, volume, mute; } cc_now;
static struct { uint32_t device, stream, output, in_stream, input; } cc_id;     /* streams to and from us; output, input: the sources */

static uint32_t cc_words(void *to, uint32_t room, uint32_t *size, const uint32_t *w, uint32_t n)
{
    uint32_t i;
    if (to && room < 4 * n)
        return CC_SIZE;
    for (i = 0; to && i < n; i++)
        ((uint32_t *)to)[i] = w[i];
    if (size)
        *size = 4 * n;
    return 0;
}
static uint32_t cc_one(void *to, uint32_t room, uint32_t *size, uint32_t v) { return cc_words(to, room, size, &v, 1); }

/* 0 = answered; to = 0: only the size */
static uint32_t cc_answer(uint32_t id, const struct cc_addr *a, uint32_t room, void *to, uint32_t *size)
{
    /* 44100.0 as a double is 0x40e58880 00000000; format: linear, signed and packed, 4 bytes a frame, 2 channels, 16 bits */
    static const uint32_t rate[4] = { 0, 0x40e58880u, 0, 0x40e58880u };
    static const uint32_t format[14] = { 0, 0x40e58880u, CC('l', 'p', 'c', 'm'), 0xc, 4, 1, 4, 2, 16, 0, 0, 0x40e58880u, 0, 0x40e58880u };
    static const uint32_t stereo[2] = { 1, 2 }, db[4] = { 0, 0xc04e0000u, 0, 0 };       /* -60 to 0 dB */
    static const uint32_t db_in[4] = { 0, 0xc04e0000u, 0, 0x40400000u };    /* the microphone up to +32 dB: Apple's rules for the iPhone 4S ask for it (Run 240) */
    uint32_t all[4], place[13] = { 0x00650002u, 0, 2, 1, 0, 0, 0, 0, 2 }, text = ~0u;
    int dev = id == cc_id.device, src = id == cc_id.output || id == cc_id.input;
    int in = id == cc_id.in_stream || id == cc_id.input || (dev && a->scope == CC_IN);
    if (!dev && !src && id != cc_id.stream && id != cc_id.in_stream)
        return CC_OBJECT;
    switch (a->what) {
    case CC('c', 'l', 'a', 's'): return cc_one(to, room, size, dev ? CC('a', 'd', 'e', 'v') : src ? CC('d', 's', 'r', 'c') : CC('a', 's', 't', 'r'));
    case CC('b', 'c', 'l', 's'): return cc_one(to, room, size, src ? CC('s', 'l', 'c', 't') : CC('a', 'o', 'b', 'j'));
    case CC('s', 't', 'd', 'v'): return cc_one(to, room, size, dev ? 1u : cc_id.device);
    case CC('c', 's', 'c', 'p'): return cc_one(to, room, size, !src ? CC_GLOBAL : in ? CC_IN : CC_OUT);
    case CC('o', 'w', 'n', 'd'):
        all[0] = cc_id.stream; all[1] = cc_id.output; all[2] = cc_id.in_stream; all[3] = cc_id.input;
        return cc_words(to, room, size, all, dev ? 4 : 0);
    case CC('s', 't', 'm', '#'):
        all[0] = in ? cc_id.in_stream : cc_id.stream; all[1] = cc_id.in_stream;
        return cc_words(to, room, size, all, a->scope == CC_GLOBAL ? 2 : a->scope == CC_OUT || in ? 1 : 0);
    case CC('a', 'k', 'i', 'n'): return cc_words(to, room, size, all, 0);
    case CC('t', 'r', 'a', 'n'): return cc_one(to, room, size, CC('b', 'l', 't', 'n'));
    case CC('t', 'e', 'r', 'm'): return cc_one(to, room, size, in ? CC('m', 'i', 'c', 'r') : CC('s', 'p', 'k', 'r'));
    case CC('s', 'd', 'i', 'r'): return cc_one(to, room, size, (uint32_t)in);          /* 1 = from the device */
    case CC('s', 's', 'c', '#'): case CC('s', 's', 'r', 'c'): case CC('s', 'c', 'a', 'i'): case CC('s', 'c', 'c', 'i'):
        return cc_one(to, room, size, in ? CC_MIC : CC_SPEAKER);
    case CC('o', 'i', 'n', 'k'): return cc_one(to, room, size, ~0u);
    case CC('f', 's', 'i', 'z'): return cc_one(to, room, size, CC_PERIOD);
    case CC('s', 'p', 'a', 'n'): return cc_one(to, room, size, 0x3f000000u);
    case CC('n', 's', 'r', 't'): case CC('a', 's', 'r', 't'): return cc_words(to, room, size, rate, 2);
    case CC('n', 's', 'r', '#'): return cc_words(to, room, size, rate, 4);
    case CC('s', 'f', 'm', 't'): case CC('p', 'f', 't', ' '): return cc_words(to, room, size, format, 10);
    case CC('s', 'f', 'm', 'a'): case CC('p', 'f', 't', 'a'): return cc_words(to, room, size, format, 14);
    case CC('d', 'c', 'h', '2'): return cc_words(to, room, size, stereo, 2);
    case CC('s', 'r', 'n', 'd'): return cc_words(to, room, size, place, 13);
    case CC('v', 'd', 'b', '#'): return cc_words(to, room, size, in ? db_in : db, 4);
    /* yes, or the first and only choice */
    case CC('l', 'i', 'v', 'n'): case CC('s', 'a', 'c', 't'): case CC('s', 'c', 'h', 'n'): return cc_one(to, room, size, 1);
    case CC('j', 'a', 'c', 'k'): return a->scope == CC_OUT ? cc_one(to, room, size, 1) : CC_UNKNOWN;
    case CC('g', 'o', 'i', 'n'): case CC('g', 'o', 'n', 'e'): return cc_one(to, room, size, cc_now.running);
    case CC('v', 'o', 'l', 'd'): return cc_one(to, room, size, in ? 0 : cc_now.volume);
    case CC('m', 'u', 't', 'e'): return cc_one(to, room, size, in ? 0 : cc_now.mute);
    /* no, or none */
    case CC('h', 'i', 'd', 'n'): case CC('v', '2', 'd', 'b'): case CC('s', 'a', 'f', 't'):
    case CC('v', 'o', 'l', 'm'): case CC('s', 'f', 'l', 't'): case CC('c', 'l', 'k', 'd'):
    case CC('c', 'e', 'l', 'm'): case CC('d', 'f', 'l', 't'): case CC('s', 'm', 'u', 't'): case CC('s', 'o', 'l', 'o'): case CC('l', 't', 'n', 'c'):
    case CC('i', 's', 'u', 'b'):
    case CC('l', 'c', 'd', 'v'): case CC('l', 'c', 's', 'v'): case CC('m', 'd', 'd', '#'): case CC('p', 'l', 'u', 'g'): return cc_one(to, room, size, 0);
    case CC('l', 'n', 'a', 'm'): text = !src ? 0 : in ? 4 : 3; break;
    case CC('l', 'm', 'a', 'k'): text = 1; break;
    case CC('u', 'i', 'd', ' '): case CC('m', 'u', 'i', 'd'): text = 2; break;
    case CC('s', 'c', 'i', 'n'): text = in ? 4 : 3; break;
    case CC('r', 's', 'r', 'c'): text = 5; break;
    case CC('s', 'l', 'a', 'y'): all[0] = 1; all[1] = 2; all[2] = all[3] = 0; return cc_words(to, room, size, all, 4);
    case CC('l', 's', 'c', 'n'):                /* the name of a source, through two pointers */
        if (to) {
            const struct cc_names *n = to;
            if (room < sizeof(*n) || !n->out || n->out_size < sizeof(void *))
                return CC_SIZE;
            *n->out = cc_text(in ? 4 : 3);
        }
        if (size)
            *size = sizeof(struct cc_names);
        return 0;
    default: return CC_UNKNOWN;
    }
    if (to && room < sizeof(void *))
        return CC_SIZE;
    if (to)
        *(const void **)to = cc_text(text);
    if (size)
        *size = sizeof(void *);
    return 0;
}

static uint32_t cc_settable(uint32_t what)      /* the names that Apple's dummy device takes; goin = 1 starts the device (Run 234: refused, so nothing played) */
{
    switch (what) {
    case CC('a', 's', 'r', 't'): case CC('c', 'd', 'f', 't'): case CC('c', 's', 'r', 'b'): case CC('c', 's', 'r', 'c'): case CC('g', 'o', 'i', 'n'): case CC('i', 's', 'u', 'a'):
    case CC('i', 's', 'u', 'b'): case CC('l', 'c', 's', 'u'): case CC('l', 'c', 's', 'v'): case CC('l', 'i', 's', 'a'): case CC('l', 'i', 's', 'q'): case CC('l', 'i', 's', 'r'):
    case CC('m', 'd', 'd', 's'): case CC('m', 'u', 't', 'd'): case CC('m', 'u', 't', 'e'): case CC('n', 's', 'r', 's'): case CC('n', 's', 'r', 't'): case CC('o', 'i', 'n', 'k'):
    case CC('p', 'f', 't', ' '): case CC('s', 'a', 'c', 's'): case CC('s', 'a', 'c', 't'): case CC('s', 'c', 'c', 'i'): case CC('s', 'f', 'm', 's'): case CC('s', 'f', 'm', 't'):
    case CC('s', 'm', 'u', 't'): case CC('s', 'o', 'l', 'n'): case CC('s', 'o', 'l', 'o'): case CC('s', 'p', 'a', 'm'): case CC('s', 'p', 'a', 'n'): case CC('s', 's', 'r', 'c'):
    case CC('s', 'v', 'l', 'c'): case CC('s', 'v', 'l', 'd'): case CC('s', 'v', 'l', 'm'): case CC('v', 'o', 'l', 'c'): case CC('v', 'o', 'l', 'd'): case CC('v', 'o', 'l', 'm'):
        return 1;
    }
    return 0;
}
/* Remembers what iOS sets, for its next question: running, volume in dB (a float) and mute. */
static uint32_t cc_set(uint32_t id, const struct cc_addr *a, uint32_t n, const void *v)
{
    if (!cc_settable(a->what))
        return CC_UNKNOWN;
    if (n < 4 || !v)
        return CC_SIZE;
    if (id == cc_id.device && a->scope != CC_IN)
        switch (a->what) {
        case CC('g', 'o', 'i', 'n'): cc_now.running = *(const uint32_t *)v != 0; break;
        case CC('v', 'o', 'l', 'd'): cc_now.volume = *(const uint32_t *)v; break;
        case CC('m', 'u', 't', 'e'): cc_now.mute = *(const uint32_t *)v != 0; break;
        }
    return 0;
}

/* The loudest sample, 0 to 32768, of 16 bit stereo. */
static uint32_t cc_loudest(const uint32_t *pcm, uint32_t frames)
{
    uint32_t i, top = 0;
    for (i = 0; i < frames; i++) {
        int32_t l = (int16_t)pcm[i], r = (int16_t)(pcm[i] >> 16);
        if (l < 0) l = -l;
        if (r < 0) r = -r;
        if ((uint32_t)l > top) top = (uint32_t)l;
        if ((uint32_t)r > top) top = (uint32_t)r;
    }
    return top;
}

/* iOS's volume (a float in dB, -60 to 0 as we offer, Apple's rules for this iPhone begin at -58) as a factor, 32768 = 1.  A third of the dB, because the phone's
 * speaker is small: half of the slider becomes -10 dB, the last step before silence -20 dB. */
static uint32_t cc_gain(uint32_t db_bits, uint32_t mute)
{
    static const uint16_t step5[13] = { 32768, 27047, 22325, 18427, 15210, 12554, 10362, 8553, 7060, 5827, 4810, 3970, 3277 };
    union { uint32_t u; float f; } v = { db_bits };
    uint32_t t, i;
    if (mute || !(v.f > -57.9f))        /* also for a value that is no number */
        return 0;
    if (v.f >= 0)
        return 32768;
    t = (uint32_t)(-v.f * 256.0f);      /* 1280 = 5 dB */
    for (i = 0; t >= 1280; t -= 1280)
        i++;
    return step5[i] - (((uint32_t)step5[i] - step5[i + 1]) * t >> 8) / 5;
}

/* Both sides together: the phone has one speaker.  The volume goes from one value to the other without a jump; at most 1024 frames. */
static void cc_mono(int16_t *to, const uint32_t *pcm, uint32_t frames, uint32_t from, uint32_t gain)
{
    uint32_t i;
    for (i = 0; i < frames; i++) {
        int32_t g = (int32_t)from + (((int32_t)gain - (int32_t)from) * (int32_t)i >> 10);
        to[i] = (int16_t)(((int16_t)pcm[i] + (int16_t)(pcm[i] >> 16)) / 2 * g / 32768);
    }
}

/* The clock: a point every CC_PERIOD samples, counted from the start.  ticks = length of a period. */
struct cc_clock { uint64_t at, ticks; uint32_t periods; };
static uint64_t cc_div(uint64_t n, uint32_t d)  /* there is no library for it */
{
    uint64_t q = 0, r = 0;
    int i;
    for (i = 63; i >= 0; i--) {
        r = r << 1 | (n >> i & 1);
        if (r >= d) { r -= d; q |= 1ull << i; }
    }
    return q;
}
static void cc_clock_start(struct cc_clock *c, uint64_t now, uint32_t numer, uint32_t denom)
{
    c->at = now;
    c->ticks = cc_div(250000000ull * denom, numer);     /* CC_PERIOD / CC_RATE = a quarter of a second in ns */
    c->periods = 0;
}
static void cc_clock_go(struct cc_clock *c, uint64_t now)
{
    while (c->ticks && now - c->at >= c->ticks && now > c->at) {
        c->at += c->ticks;
        c->periods++;
    }
}
