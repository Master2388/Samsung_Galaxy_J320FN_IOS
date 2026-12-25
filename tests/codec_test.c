/* Host test of tools/iosbin/j3codec.h: the answers of our sound device to CoreAudio. */
#include <stdlib.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned text_asked;
static const void *cc_text(unsigned which) { text_asked |= 1u << which; return "text"; }
#include "../tools/iosbin/j3codec.h"
static uint32_t get(uint32_t id, uint32_t what, uint32_t scope, void *to, uint32_t room, uint32_t *n)
{
    struct cc_addr a = { what, scope, 0 };
    return cc_answer(id, &a, room, to, n);
}
int main(void)
{
    static const uint32_t all[] = { CC('c','l','a','s'), CC('b','c','l','s'), CC('s','t','d','v'), CC('c','s','c','p'), CC('o','w','n','d'), CC('s','t','m','#'),
        CC('t','r','a','n'), CC('t','e','r','m'), CC('f','s','i','z'), CC('n','s','r','t'), CC('n','s','r','#'), CC('s','f','m','t'), CC('s','f','m','a'),
        CC('d','c','h','2'), CC('s','r','n','d'), CC('v','d','b','#'), CC('s','a','f','t'), CC('s','a','c','t'), CC('s','c','c','i'), CC('s','s','r','c'), CC('s','s','c','#'), CC('s','l','a','y'), CC('s','d','i','r'), CC('r','s','r','c'),
        CC('h','i','d','n'), CC('u','i','d',' '), CC('l','n','a','m'), CC('l','i','v','n') };
    struct { uint32_t pad, guard0; uint32_t w[16], guard1; } b __attribute__((aligned(8)));
    struct cc_clock c;
    uint32_t i, id, n, m, v;
    double d;
    cc_id.device = 40; cc_id.stream = 41; cc_id.output = 42; cc_id.in_stream = 43; cc_id.input = 44;
    for (id = 40; id < 45; id++)
        for (i = 0; i < sizeof(all) / 4; i++) {
            memset(&b, 0xa5, sizeof(b));
            assert(!get(id, all[i], CC_OUT, 0, 0, &n) && n <= sizeof(b.w));
            assert(!get(id, all[i], CC_OUT, b.w, n, &m) && m == n);     /* the size asked for is enough, and nothing is written beyond it */
            assert(b.guard0 == 0xa5a5a5a5 && b.guard1 == 0xa5a5a5a5);
            assert(n == sizeof(b.w) || ((uint8_t *)b.w)[n] == 0xa5);
            if (n >= 4) assert(get(id, all[i], CC_OUT, b.w, n - 1, &m) == CC_SIZE);
        }
    assert(!get(40, CC('c','l','a','s'), 0, &v, 4, &n) && v == CC('a','d','e','v') && !get(41, CC('c','l','a','s'), 0, &v, 4, &n) && v == CC('a','s','t','r'));
    assert(!get(40, CC('n','s','r','t'), 0, &d, 8, &n) && d == 44100.0 && n == 8);
    assert(!get(41, CC('s','f','m','t'), 0, b.w, 64, &n) && n == 40 && !memcmp(b.w, &d, 8) && b.w[2] == 0x6c70636d && b.w[4] == b.w[6] && b.w[4] == b.w[7] * b.w[8] / 8);
    assert(!get(42, CC('v','d','b','#'), 0, b.w, 64, &n) && n == 16 && (memcpy(&d, b.w, 8), d == -60.0));
    /* iOS refuses the device without an input (Run 233); one stream each way, both when asked for all */
    assert(!get(40, CC('s','t','m','#'), CC_IN, b.w, 64, &n) && n == 4 && b.w[0] == 43 && !get(40, CC('s','t','m','#'), CC_OUT, b.w, 64, &n) && n == 4 && b.w[0] == 41);
    assert(!get(40, CC('s','t','m','#'), CC_GLOBAL, b.w, 64, &n) && n == 8 && b.w[0] == 41 && b.w[1] == 43);
    assert(!get(43, CC('s','d','i','r'), 0, &v, 4, &n) && v == 1 && !get(41, CC('s','d','i','r'), 0, &v, 4, &n) && v == 0);
    assert(!get(40, CC('s','s','c','#'), CC_IN, &v, 4, &n) && v == CC_MIC && !get(40, CC('s','s','r','c'), CC_OUT, &v, 4, &n) && v == CC_SPEAKER);
    assert(!get(44, CC('s','c','c','i'), CC_GLOBAL, &v, 4, &n) && v == CC_MIC && !get(42, CC('s','c','a','i'), CC_GLOBAL, &v, 4, &n) && v == CC_SPEAKER);
    assert(!get(44, CC('c','s','c','p'), 0, &v, 4, &n) && v == CC_IN && !get(40, CC('o','w','n','d'), 0, 0, 0, &n) && n == 16);
    {
        const void *name = 0;
        struct cc_names t = { &v, 4, &name, sizeof(name) };
        assert(!get(40, CC('l','s','c','n'), CC_IN, &t, sizeof(t), &n) && name && n == sizeof(t) && text_asked & 16);
        t.out_size = 1; assert(get(40, CC('l','s','c','n'), CC_IN, &t, sizeof(t), &n) == CC_SIZE);
    }
    assert(!get(40, CC('h','i','d','n'), 0, &v, 4, &n) && v == 0);
    assert(get(99, CC('c','l','a','s'), 0, 0, 0, &n) == CC_OBJECT && get(40, CC('r','t','c','f'), 0, 0, 0, &n) == CC_UNKNOWN);
    assert(cc_settable(CC('n','s','r','t')) && !cc_settable(CC('u','i','d',' ')));
    {   /* start and stop, volume and mute are taken and given back (Run 234: start refused) */
        struct cc_addr s = { CC('g','o','i','n'), CC_GLOBAL, 0 }, u = { CC('u','i','d',' '), CC_GLOBAL, 0 };
        uint32_t one = 1, zero = 0, db = 0xc1f00000u;
        assert(cc_settable(s.what) && !cc_set(40, &s, 4, &one) && !get(40, s.what, CC_GLOBAL, &v, 4, &n) && v == 1);
        assert(!cc_set(40, &s, 4, &zero) && !get(40, s.what, CC_GLOBAL, &v, 4, &n) && v == 0);
        assert(cc_set(40, &s, 2, &one) == CC_SIZE && cc_set(40, &u, 4, &one) == CC_UNKNOWN);
        s.what = CC('v','o','l','d'); s.scope = CC_OUT; assert(!cc_set(40, &s, 4, &db) && !get(40, s.what, CC_OUT, &v, 4, &n) && v == db);
        s.what = CC('m','u','t','e'); assert(!cc_set(40, &s, 4, &one) && !get(40, s.what, CC_OUT, &v, 4, &n) && v == 1 && !get(40, s.what, CC_IN, &v, 4, &n) && v == 0);
    }
    assert(text_asked & 4 && cc_div(1000000007ull * 12345, 12345) == 1000000007ull && cc_div(7, 8) == 0);
    {
        const uint32_t some[3] = { 0, 0x0005fffdu, 0x80000001u };
        int16_t m[3];
        cc_mono(m, some, 3, 32768, 32768); assert(m[0] == 0 && m[1] == 1 && m[2] == -16383);
        {   /* the volume: never above 1, always falling, half of the slider is -10 dB */
            uint32_t k, last = 32769, g;
            union { float f; uint32_t u; } d;
            for (k = 0; k <= 700; k++) { d.f = -(float)k / 10; g = cc_gain(d.u, 0); assert(g <= last && (k >= 579 ? !g : g >= 3270)); last = g; }
            d.f = -30; assert(abs((int)cc_gain(d.u, 0) - 10362) < 3 && !cc_gain(d.u, 1) && !cc_gain(0x7fc00000u, 0) && cc_gain(0, 0) == 32768);
            d.f = 20; assert(cc_gain(d.u, 0) == 32768);
        }
        {
            uint32_t full[1024], k; int16_t o[1024];
            for (k = 0; k < 1024; k++) full[k] = 0x80008000u;
            cc_mono(o, full, 1024, 0, 32768); for (k = 1; k < 1024; k++) assert(o[k] <= o[k - 1] && o[k - 1] - o[k] <= 33);
            cc_mono(o, full, 1024, 32768, 0); for (k = 1; k < 1024; k++) assert(o[k] >= o[k - 1]);
        }
        assert(cc_loudest(some, 1) == 0 && cc_loudest(some, 2) == 5 && cc_loudest(some, 3) == 32768 && cc_loudest(some, 0) == 0);
    }
    cc_clock_start(&c, 1000, 125, 3);   /* 24 MHz */
    assert(c.ticks == 6000000);
    cc_clock_go(&c, 500); assert(!c.periods);                                           /* never back */
    cc_clock_go(&c, 1000 + 6000000ull * 7 + 5); assert(c.periods == 7 && c.at == 1000 + 6000000ull * 7);
    puts("codec ok");
    return 0;
}
