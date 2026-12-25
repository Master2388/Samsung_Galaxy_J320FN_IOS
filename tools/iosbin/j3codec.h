/* What our sound device answers (j3codec.c, tests/codec_test.c).  The questions are CoreAudio's (four letters), the answers those of a device with
 * one stream of 16 bit stereo at 44100 Hz and one output, the speaker; Apple's own dummy device (NullHALPlugin) shows which ones are needed.
 * The user provides cc_text(which) = a new CFString: 0 name, 1 maker, 2 UID, 3 output. */
#include <stdint.h>
#define CC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
#define CC_UNKNOWN CC('w', 'h', 'o', '?')
#define CC_SIZE    CC('!', 's', 'i', 'z')
#define CC_OBJECT  CC('!', 'o', 'b', 'j')
#define CC_OUT     CC('o', 'u', 't', 'p')
#define CC_RATE    44100u
#define CC_PERIOD  11025u               /* the clock gives a point every quarter of a second */
#define CC_FRAMES  4096u                /* most that iOS may hand over at once */
struct cc_addr { uint32_t what, scope, element; };
static struct { uint32_t device, stream, output; } cc_id;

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
    uint32_t both[2], place[13] = { 0x00650002u, 0, 2, 1, 0, 0, 0, 0, 2 }, text = ~0u;
    int dev = id == cc_id.device, out = id == cc_id.output;
    if (!dev && !out && id != cc_id.stream)
        return CC_OBJECT;
    switch (a->what) {
    case CC('c', 'l', 'a', 's'): return cc_one(to, room, size, dev ? CC('a', 'd', 'e', 'v') : out ? CC('d', 's', 'r', 'c') : CC('a', 's', 't', 'r'));
    case CC('b', 'c', 'l', 's'): return cc_one(to, room, size, out ? CC('s', 'l', 'c', 't') : CC('a', 'o', 'b', 'j'));
    case CC('s', 't', 'd', 'v'): return cc_one(to, room, size, dev ? 1u : cc_id.device);
    case CC('c', 's', 'c', 'p'): return cc_one(to, room, size, out ? CC_OUT : CC('g', 'l', 'o', 'b'));
    case CC('o', 'w', 'n', 'd'):
        both[0] = cc_id.stream; both[1] = cc_id.output;
        return cc_words(to, room, size, both, dev ? 2 : 0);
    case CC('s', 't', 'm', '#'):
        return cc_words(to, room, size, &cc_id.stream, a->scope == CC_OUT || a->scope == CC('g', 'l', 'o', 'b') ? 1 : 0);
    case CC('a', 'k', 'i', 'n'): return cc_words(to, room, size, both, 0);
    case CC('t', 'r', 'a', 'n'): return cc_one(to, room, size, CC('b', 'l', 't', 'n'));
    case CC('t', 'e', 'r', 'm'): return cc_one(to, room, size, CC('s', 'p', 'k', 'r'));
    case CC('o', 'i', 'n', 'k'): return cc_one(to, room, size, ~0u);
    case CC('f', 's', 'i', 'z'): return cc_one(to, room, size, CC_PERIOD);
    case CC('s', 'p', 'a', 'n'): return cc_one(to, room, size, 0x3f000000u);
    case CC('n', 's', 'r', 't'): case CC('a', 's', 'r', 't'): return cc_words(to, room, size, rate, 2);
    case CC('n', 's', 'r', '#'): return cc_words(to, room, size, rate, 4);
    case CC('s', 'f', 'm', 't'): case CC('p', 'f', 't', ' '): return cc_words(to, room, size, format, 10);
    case CC('s', 'f', 'm', 'a'): case CC('p', 'f', 't', 'a'): return cc_words(to, room, size, format, 14);
    case CC('d', 'c', 'h', '2'): return cc_words(to, room, size, stereo, 2);
    case CC('s', 'r', 'n', 'd'): return cc_words(to, room, size, place, 13);
    case CC('v', 'd', 'b', '#'): return cc_words(to, room, size, db, 4);
    /* yes, or the first and only choice */
    case CC('l', 'i', 'v', 'n'): case CC('s', 'c', 'a', 'i'): case CC('s', 'c', 'i', 'i'): case CC('s', 's', 'c', '#'): case CC('s', 's', 'r', 'c'):
    case CC('s', 'c', 'h', 'n'): return cc_one(to, room, size, 1);
    case CC('j', 'a', 'c', 'k'): return a->scope == CC_OUT ? cc_one(to, room, size, 1) : CC_UNKNOWN;
    /* no, or none */
    case CC('h', 'i', 'd', 'n'): case CC('m', 'u', 't', 'e'): case CC('v', '2', 'd', 'b'): case CC('a', 's', 'c', 't'): case CC('a', 's', 'f', 't'):
    case CC('v', 'o', 'l', 'd'): case CC('v', 'o', 'l', 'm'): case CC('s', 'd', 'i', 'r'): case CC('s', 'f', 'l', 't'): case CC('c', 'l', 'k', 'd'):
    case CC('c', 'e', 'l', 'm'): case CC('d', 'f', 'l', 't'): case CC('s', 'm', 'u', 't'): case CC('s', 'o', 'l', 'o'): case CC('l', 't', 'n', 'c'):
    case CC('i', 's', 'u', 'b'): case CC('g', 'o', 'i', 'n'): case CC('g', 'o', 'n', 'e'): return cc_one(to, room, size, 0);
    case CC('l', 'n', 'a', 'm'): text = out ? 3 : 0; break;
    case CC('l', 'm', 'a', 'k'): text = 1; break;
    case CC('u', 'i', 'd', ' '): case CC('m', 'u', 'i', 'd'): text = 2; break;
    case CC('s', 'c', 'i', 'n'): text = 3; break;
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

static uint32_t cc_settable(uint32_t what)      /* taken and ignored so far */
{
    switch (what) {
    case CC('n', 's', 'r', 't'): case CC('s', 'f', 'm', 't'): case CC('p', 'f', 't', ' '): case CC('o', 'i', 'n', 'k'): case CC('m', 'u', 't', 'e'):
    case CC('v', 'o', 'l', 'm'): case CC('v', 'o', 'l', 'd'): case CC('s', 's', 'r', 'c'): case CC('a', 's', 'c', 't'): return 1;
    }
    return 0;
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
