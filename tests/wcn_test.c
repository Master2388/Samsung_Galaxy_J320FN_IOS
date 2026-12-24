/* Host test of wcn_frame.h with the chip's own answers (docs/WIFI.md). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../tools/xnushim_j3/wcn_frame.h"
#include "../tools/xnushim_j3/wcn_sdio.h"
#include "../tools/xnushim_j3/wcn_msg.h"
#include "../tools/xnushim_j3/wcn_join.h"
#include "../tools/xnushim_j3/hostid.h"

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
    {   /* messages: made after the driver's structures; two beacons of one network, one of another, an answer, scan done */
        static const uint8_t open[8] = { 1, 0, 2, 0x4a, 0x33, 0, 0, 1 };
        uint32_t p[33], rx[256], n = 8, k, cut;
        uint8_t *b = (uint8_t *)rx;
        struct wcn_seen s;
        assert(wcn_free(0) == 0 && wcn_free(1) == 1 && wcn_free(3) == 2 && wcn_free(7) == -1);
        assert(wcn_free(0xf8) == 0 && wcn_free(0xff) == -1 && wcn_free(-1) == -1);
        assert(wcn_msg(p, MSG_OPEN, open, 8, 7) == 76);
        assert(p[0] == 0x004c0100u && p[1] == 0x00081600u && p[15] == 7 && p[16] == p[1] && !memcmp(&p[17], open, 8));
        assert(wcn_msg(p, MSG_CLOSE, open, 1, 0) == 72 && p[18] == 0);
        memset(rx, 0, sizeof(rx));
        memcpy(b + n, "\x01\x16\x04\x00\x00\x00\x00\x00", 8); n += 8;
        for (k = 0; k < 3; k++) {
            uint8_t *f = b + n;
            f[1] = EV_SCAN_FRAME; f[2] = 8 + 41;                /* 49 bytes, filled up to 52 */
            f[6] = k == 2 ? 11 : 6; f[8] = (uint8_t)(-70 + (int)k); f[9] = 0xff; f[10] = 41;
            f[12 + 16] = 0xaa; f[12 + 21] = k == 2 ? 2 : 1;
            n += 4 + 52;
        }
        b[n + 1] = EV_SCAN_DONE; n += 4;
        memset(b + n, 0xff, 4); n += 4;
        memset(&s, 0, sizeof(s));
        wcn_take(&s, rx, n);
        assert(s.messages == 5 && s.frames == 3 && s.nets == 2 && s.best == -68 && s.channels == (1u << 6 | 1u << 11));
        assert(s.open_ok == 0x100 && !s.scan_ok && s.done == 1 && !s.other_first);
        b[9] = 144; b[8] = 0;                                   /* an event that is not known here */
        memset(&s, 0, sizeof(s));
        wcn_take(&s, rx, n);
        assert(s.other_first == 0x190 && s.other_last == 0x190 && !s.open_ok && s.done == 1);
        {   /* the end of a scan as this firmware reports it: a scan report with 1 in front and no frame */
            static const uint32_t e[5] = { 0, 0, 0x00088a00u, 1, 0 };
            memset(&s, 0, sizeof(s));
            wcn_take(&s, e, sizeof(e));
            assert(s.done == 1 && s.messages == 1 && !s.frames && !s.nets && !s.other_first);
        }
        for (cut = 0; cut < n; cut++) {                         /* cut off anywhere: never reads past the end */
            uint32_t *c = malloc((cut + 3) & ~3u);
            memcpy(c, rx, cut);
            memset(&s, 0, sizeof(s));
            wcn_take(&s, c, cut);
            free(c);
        }
        srand(1);
        for (k = 0; k < 20000; k++) {
            uint32_t len = (uint32_t)rand() % 200, *c = malloc((len + 3) & ~3u), i2;
            for (i2 = 0; i2 < len; i2++)
                ((uint8_t *)c)[i2] = (uint8_t)(rand() % 3 ? rand() % 12 : i2 % 4 == 1 ? EV_SCAN_FRAME : rand());
            memset(&s, 0, sizeof(s));
            wcn_take(&s, c, len);
            assert(s.nets <= 32);
            free(c);
        }
    }
    {   /* the list of networks for iOS */
        static struct wcn_aps l;
        struct wcn_seen s;
        uint32_t rx[64], k, n;
        uint8_t *b = (uint8_t *)rx, *f = b + 20;
        static const uint8_t tags[] = { 0, 3, 'a', 'b', 'c', 1, 2, 0x82, 0x84, 3, 1, 5, 7, 2, 'X', 'Y',      /* 7 is left out */
            221, 6, 0, 0x50, 0xf2, 1, 1, 0, 221, 4, 0, 0x50, 0xf2, 2, 48, 2, 1, 0 };
        memset(rx, 0, sizeof(rx));
        memset(&s, 0, sizeof(s));
        s.aps = &l;
        n = 36 + sizeof(tags);
        b[9] = EV_SCAN_FRAME; b[10] = (uint8_t)(8 + n);
        b[14] = 6; b[16] = (uint8_t)-50; b[17] = 0xff; b[18] = (uint8_t)n;
        f[0] = 0x80; f[16] = 2; f[21] = 7; f[32] = 100; f[34] = 0x11; f[35] = 4;
        memcpy(f + 36, tags, sizeof(tags));
        wcn_take(&s, rx, 20 + ((n + 3) & ~3u));
        assert(l.n == 1 && l.ap[0].ssid_len == 3 && !memcmp(l.ap[0].ssid, "abc", 3) && l.ap[0].channel == 5);
        assert(l.ap[0].rssi == -50 && l.ap[0].beacon == 100 && l.ap[0].cap == 0x411 && l.ap[0].bssid[5] == 7);
        assert(l.ap[0].ie_len == 5 + 4 + 3 + 8 + 4 && l.ap[0].ies[20] == 48);
        f[38] = 0;                                              /* now hidden: the known name stays */
        wcn_take(&s, rx, 20 + ((n + 3) & ~3u));
        assert(l.n == 1 && l.ap[0].ssid_len == 3);
        f[0] = 0xd0; f[21] = 8;                                 /* neither beacon nor answer */
        wcn_take(&s, rx, 20 + ((n + 3) & ~3u));
        assert(l.n == 1);
        f[0] = 0x50; f[37] = 200;                               /* a part longer than the frame */
        wcn_take(&s, rx, 20 + ((n + 3) & ~3u));
        assert(l.n == 2 && !l.ap[1].ssid_len && !l.ap[1].ie_len && l.ap[1].channel == 6);
        for (k = 0; k < 3; k++) {
            wcn_ap_older(&l);
            l.ap[1].age = 0;
            wcn_ap_drop(&l);
        }
        assert(l.n == 1 && l.ap[0].bssid[5] == 8);
        for (k = 0; k < 40; k++) {                              /* more networks than places: the weakest goes */
            f[21] = (uint8_t)(100 + k);
            b[16] = (uint8_t)(-90 + (int)k);
            wcn_take(&s, rx, 20 + ((n + 3) & ~3u));
        }
        assert(l.n == WCN_APS);
        for (k = 0; k < l.n; k++)
            assert(l.ap[k].rssi >= -82);
        for (k = 0; k < 200000; k++) {                          /* anything at all */
            uint32_t len = 36 + (uint32_t)rand() % 300, i2, *c = malloc((len + 3) & ~3u);
            for (i2 = 0; i2 < len; i2++)
                ((uint8_t *)c)[i2] = (uint8_t)(rand() % 2 ? rand() % 60 : rand());
            *(uint8_t *)c = 0x80;
            wcn_ap_take(&l, c, 0, len, (uint32_t)rand() % 20, -(rand() % 100));
            free(c);
            assert(l.n <= WCN_APS);
        }
        for (k = 0; k < l.n; k++)
            assert(l.ap[k].ssid_len <= 32 && l.ap[k].ie_len <= WCN_IES && l.ap[k].channel >= 1 && l.ap[k].channel <= 14);
    }
    {   /* the device ID: right form, always the same, different for another chip */
        uint32_t cid[4] = { 1, 2, 3, 4 }, k;
        char a[37], b[37], c[37];
        host_id(cid, a);
        host_id(cid, b);
        cid[2] ^= 1;
        host_id(cid, c);
        assert(strlen(a) == 36 && !strcmp(a, b) && strcmp(a, c) && a[14] == '4' && strchr("89AB", a[19]));
        for (k = 0; k < 36; k++)
            assert(k == 8 || k == 13 || k == 18 || k == 23 ? a[k] == '-' : !!strchr("0123456789ABCDEF", a[k]));
    }
    {   /* joining */
        static const uint8_t name[4] = { 't', 'e', 's', 't' };
        static struct wcn_aps l;
        struct wcn_want t;
        struct wcn_seen s;
        uint8_t q[JOIN_REQ], d[MSG_DATA], f[18], *b;
        uint32_t p[100], rx[64], n, i, cmd, k;
        static const uint8_t rsn[22] = { 48, 20, 1, 0, 0, 15, 0xac, 2, 1, 0, 0, 15, 0xac, 4, 1, 0, 0, 15, 0xac, 2, 0, 0 };
        memset(q, 0, sizeof(q));
        q[8] = 8; q[12] = 4; memcpy(q + 16, name, 4); q[60] = 32;
        assert(!wcn_want(&t, q, 104) && t.ssid_len == 4 && !memcmp(t.ssid, name, 4) && t.auth == 0x80000);
        assert(wcn_want(&t, q, 103) == 4);
        q[8] = 2; assert(wcn_want(&t, q, 104) == 3); q[8] = 8;
        q[12] = 33; assert(wcn_want(&t, q, 104) == 2);
        q[12] = 0; assert(wcn_want(&t, q, 104) == 2);
        q[12] = 32; assert(!wcn_want(&t, q, 104));              /* longest name fits into the command */
        for (i = 0; (n = wcn_step(&t, i, &cmd, d)) != 0xffff; i++)
            assert(n <= MSG_DATA);
        assert(i == 10 && cmd == MSG_ESSID);
        q[12] = 4; assert(!wcn_want(&t, q, 104));
        assert(wcn_find(&t, &l) == 5);
        l.n = 3;
        for (i = 0; i < 3; i++) {
            l.ap[i].ssid_len = 4; memcpy(l.ap[i].ssid, name, 4); l.ap[i].channel = (uint8_t)(1 + i); l.ap[i].bssid[5] = (uint8_t)(1 + i);
            l.ap[i].rssi = i == 1 ? -40 : -60;
            memcpy(l.ap[i].ies, rsn, 22); l.ap[i].ie_len = 22;
        }
        l.ap[2].ssid[0] = 'x'; l.ap[2].rssi = -10;
        assert(!wcn_find(&t, &l) && t.channel == 2 && t.bssid[5] == 2 && t.group == TKIP);      /* the strongest of that name */
        q[53] = 1; assert(!wcn_want(&t, q, 104) && !wcn_find(&t, &l) && t.channel == 1);        /* the one that was asked for */
        l.ap[0].ies[13] = 2; assert(wcn_find(&t, &l) == 6);     /* no AES */
        l.ap[0].ies[8] = 0xff; l.ap[0].ies[9] = 0xff; assert(wcn_find(&t, &l) == 6);            /* wrong count */
        l.ap[0].ie_len = 21; assert(wcn_find(&t, &l) == 6);
        n = wcn_step(&t, 9, &cmd, d);
        assert(n == 6 && cmd == 12 && !memcmp(d, "\x04\x00test", 6));
        assert(wcn_msg(p, cmd, d, n, 9) == 76 && p[1] == 0x00060c00u);
        assert(wcn_step(&t, 0, &cmd, d) == 4 && cmd == 6 && d[0] == 2);
        assert(wcn_step(&t, 6, &cmd, d) == 2 && cmd == 24 && !d[0]);
        n = wcn_login_start(f, (const uint8_t *)"abcdef", (const uint8_t *)"ghijkl");
        k = wcn_data(p, f, n, 5, 3);
        b = (uint8_t *)p;
        assert(n == 18 && k == 64 + 56 && p[0] == (0x100u | k << 16) && p[1] == 0x00120002u && p[16] == p[1] && p[15] == 5 && p[17] == 3);
        assert(!memcmp(b + 64 + 38, "abcdefghijkl\x88\x8e\x01\x01\0\0", 18));
        /* the chip's reports: joined with our own request, first key message with 2 bytes in front, thrown out, answer */
        memset(rx, 0, sizeof(rx));
        b = (uint8_t *)rx;
        b[9] = EV_JOIN; b[10] = 3 + 2 + 6 + 1 + 24;
        b[12] = 1; b[15] = 6; b[23] = 24; b[24] = 1; b[25] = 0; memcpy(b + 26, rsn, 22);
        n = 12 + 36;
        b[n] = 2; b[n + 1] = 2; b[n + 2] = 2 + 21; b[n + 4 + 2 + 12] = 0x88; b[n + 4 + 2 + 13] = 0x8e; b[n + 4 + 2 + 15] = 3; b[n + 4 + 2 + 20] = 0x8a;
        k = n;
        n += 4 + 24;
        b[n + 1] = EV_LEFT; b[n + 2] = 2; b[n + 4] = 15; n += 8;
        b[n] = 1; b[n + 1] = MSG_ESSID; b[n + 2] = 4; n += 8;
        memset(&s, 0, sizeof(s));
        s.cmd = MSG_ESSID;
        wcn_take(&s, rx, n);
        assert(s.joined == 0x100 && !memcmp(s.rsn, rsn, 22) && s.logins == 1 && s.login1 == 1 && s.left == 0x1000f && s.answer == 0x100);
        b[k + 4 + 2 + 19] = 1; b[14] = 17;                      /* signed: not the first one; refused */
        memset(&s, 0, sizeof(s));
        wcn_take(&s, rx, n);
        assert(s.joined == 0x111 && !s.rsn[0] && s.logins == 1 && !s.login1);
        b[14] = 0;
        for (i = 0; i < 40000; i++) {                           /* damaged reports: never outside */
            uint32_t len = (uint32_t)rand() % (n + 1), *c = malloc((len + 3) & ~3u), j;
            memcpy(c, rx, len);
            for (j = 0; j < 3 && len; j++)
                ((uint8_t *)c)[(uint32_t)rand() % len] = (uint8_t)rand();
            memset(&s, 0, sizeof(s));
            wcn_take(&s, c, len);
            free(c);
        }
    }
    {   /* only login types that iOS 9 knows */
        static const uint8_t two[] = { 0, 2, 'a', 'b', 48, 28, 1, 0, 0, 15, 0xac, 4, 1, 0, 0, 15, 0xac, 4, 3, 0, 0, 15, 0xac, 2, 0, 15, 0xac, 6,
                                       0, 15, 0xac, 8, 0x80, 0, 50, 1, 9 };         /* WPA2 and WPA3, as a phone's hotspot sends it */
        static const uint8_t one[] = { 0, 2, 'a', 'b', 48, 20, 1, 0, 0, 15, 0xac, 4, 1, 0, 0, 15, 0xac, 4, 1, 0, 0, 15, 0xac, 2, 0x80, 0, 50, 1, 9 };
        uint8_t b[sizeof(two)], *c;
        uint32_t n, i, k;
        memcpy(b, two, sizeof(two));
        n = wcn_known_logins(b, sizeof(two));
        assert(n == sizeof(one) && !memcmp(b, one, n));
        assert(wcn_known_logins(b, n) == n && !memcmp(b, one, n));                  /* WPA2 alone: unchanged */
        memcpy(b, two, sizeof(two));
        b[23] = 8; b[27] = 9;                                                       /* only new types: unchanged */
        assert(wcn_known_logins(b, sizeof(two)) == sizeof(two) && b[23] == 8 && b[18] == 3);
        memcpy(b, two, sizeof(two));
        b[23] = 8; b[31] = 2;                                                       /* the known one last */
        assert(wcn_known_logins(b, sizeof(two)) == sizeof(one) && !memcmp(b, one, sizeof(one)));
        for (i = 0; i < 200000; i++) {
            n = (uint32_t)rand() % (sizeof(two) + 1);
            c = malloc(n ? n : 1);
            memcpy(c, two, n);
            for (k = 0; k < 3 && n; k++)
                c[(uint32_t)rand() % n] = (uint8_t)(rand() % 3 ? rand() % 9 : rand());
            assert(wcn_known_logins(c, n) <= n);
            free(c);
        }
    }
    puts("wcn OK");
    return 0;
}
