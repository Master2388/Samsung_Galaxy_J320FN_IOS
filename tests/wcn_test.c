/* Host test of wcn_frame.h with the chip's own answers (docs/WIFI.md). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../tools/xnushim_j3/wcn_frame.h"
#include "../tools/xnushim_j3/wcn_sdio.h"

static uint32_t feed(struct wcn_rx *r, const uint8_t *b, uint32_t n)
{
    uint32_t i, k = 0, got = 0;
    for (i = 0; i < n; i++)
        if ((k = wcn_feed(r, b[i])))
            got = k;
    return got;
}

int main(void)
{
    static const uint8_t ver[] = { 0x55, 0x55, 0x55, 0x7e, 0, 0x81, 0, 6, 'S', 'P', 'R', 'D', '3', 0, 0x57, 0x0a, 0x7e };
    static const uint8_t ack[] = { 0x7e, 0, 0x80, 0, 0, 0x3b, 0x5a, 0x7e };
    struct wcn_rx r;
    static uint8_t raw[WCN_DATA + 8], out[WCN_WIRE], bad[sizeof(ack)];
    uint32_t i, n;
    memset(&r, 0, sizeof(r));
    assert(feed(&r, ver, sizeof(ver)) == 12 && r.b[1] == 0x81 && !memcmp(r.b + 4, "SPRD3", 5));
    assert(feed(&r, ack, sizeof(ack)) == 6 && r.b[1] == 0x80);
    for (i = 1; i < 7; i++) {                                   /* one wrong bit is noticed */
        memcpy(bad, ack, sizeof(ack));
        bad[i] ^= 1;
        assert(!feed(&r, bad, sizeof(bad)));
    }
    assert(feed(&r, ack, sizeof(ack)) == 6);
    n = wcn_pack(out, raw, 0, 0);
    assert(n == 8 && out[0] == 0x7e && out[7] == 0x7e);
    for (i = 0; i < 32; i++)                                    /* the marks inside data */
        raw[4 + i] = i & 1 ? 0x7d : 0x7e;
    n = wcn_pack(out, raw, 2, 32);
    assert(feed(&r, out, n) == 38 && r.b[1] == 2 && r.b[4] == 0x7e && r.b[5] == 0x7d);
    memset(raw, 0x7e, sizeof(raw));
    n = wcn_pack(out, raw, 2, WCN_DATA);
    assert(n <= sizeof(out) && !feed(&r, out, n));              /* longer than any answer: dropped, no overflow */
    assert(feed(&r, ack, sizeof(ack)) == 6);
    {   /* SDIO: the packet that the chip answered in TWRP; words as in the SDIO specification */
        static const uint8_t chip[12] = { 4, 0, 12, 0, 0xff, 0xff, 0xef, 0xff, 0, 0, 0, 0 };
        uint8_t p[12];
        memset(p, 0xaa, sizeof(p));
        assert(wcn_packet(p, 12, 0) == 12 && !memcmp(p, chip, 12));
        {   /* a data part: 0x20000 bytes, as tools/wifi/wcnload.c sends it */
            static uint8_t big[8 + 0x20000];
            static const uint8_t head[8] = { 0, 0, 2, 2, 0, 0, 0xfd, 0xfd };
            static const uint32_t two[2] = { 0x80000001u, 5 };
            assert(wcn_packet(big, 2, 0x20000) == 0x20008 && !memcmp(big, head, 8));
            assert(wcn_sum(0, two, 8) == 8);    /* (1 << 1 | 1) + 5 */
        }
        assert(CMD53(1, 1, 3 + 0x20000, CMD53_BLOCKS | 256) == 0x9c000700u);
        assert(CMD52(1, 0, 6, 8) == 0x80000c08u && CMD52(0, 0, 0x841, 0) == 0x00108200u);
        assert(CMD53(1, 1, 3, 12) == 0x9400060cu && CMD53(0, 1, 12, 6) == 0x14001806u);
        for (i = 100000; i < 50000000; i += 77777) {
            uint32_t d = wcn_div(96000000u, i);
            assert(96000000u / (2 * (d + 1)) <= i);
        }
        assert(wcn_div(96000000u, 400000u) == 119);
    }
    puts("wcn OK");
    return 0;
}
