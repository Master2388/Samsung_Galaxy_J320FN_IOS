/* Messages for the Wi-Fi chip's main firmware (wifi.c; tests/wcn_test.c), after drivers/net/wireless/sc2331 (GPL-2.0):
 * wlan_cmd.h, wlan_fifo.h.  All numbers low byte first. */
#define MSG_SIGNAL      2u
#define MSG_SCAN        4u
#define MSG_OPEN        22u
#define MSG_CLOSE       23u
#define MSG_SETUP       33u             /* carries Samsung's setup commands (wlan_cmd_set_cap); its answer starts with 2 = reply */
#define EV_JOIN         128u
#define EV_LEFT         129u
#define EV_SCAN_DONE    130u
#define EV_SCAN_FRAME   138u
#define MSG_HEAD        64u             /* one block in front: interface, count, length, 14 message heads, counter */
#define MSG_TX          1024u           /* always sent in pieces of this size */
#define MSG_RX_MAX      12288u
#define MSG_DATA        64u             /* longest command */

/* setup command 40 with one word: 3 = the chip may sleep between the network's beacons (Samsung's normal setting), 0 = never */
static const uint8_t wcn_may_sleep[8] = { 1, 40, 4, 0, 3, 0, 0, 0 };

/* one command with up to MSG_DATA bytes into p, MSG_HEAD + 4 + MSG_DATA bytes; returns the length in whole words */
static uint32_t wcn_msg(uint32_t *p, uint32_t cmd, const uint8_t *d, uint32_t n, uint32_t count)
{
    uint8_t *b = (uint8_t *)p;
    uint32_t i, len = MSG_HEAD + 4u + ((n + 3u) & ~3u);
    for (i = 0; i < (MSG_HEAD + 4u + MSG_DATA) / 4u; i++)
        p[i] = 0;
    p[0] = 1u << 8 | len << 16;         /* interface 0, one message */
    p[1] = cmd << 8 | n << 16;          /* type 0 = command */
    p[15] = count;
    p[16] = p[1];
    for (i = 0; i < n && i < MSG_DATA; i++)
        b[MSG_HEAD + 4u + i] = d[i];
    return len;
}

/* first free channel to the chip, 0 to 2, from register 0x840 (a set bit = busy); -1 = none, or the register was not read */
static int wcn_free(int v)
{
    if (v < 0 || v == 0xff)
        return -1;
    return !(v & 1) ? 0 : !(v & 2) ? 1 : !(v & 4) ? 2 : -1;
}

struct wcn_aps;
/* received login frames, until the key exchange (wcn_key.h) looks at them */
#define WCN_LOGINS 4u
struct wcn_logins { uint32_t n, len[WCN_LOGINS]; uint8_t f[WCN_LOGINS][512]; };
/* what came back; only numbers leave the kernel, no names or addresses of networks */
struct wcn_seen {
    uint32_t messages, frames, nets, channels;  /* channels: bit n = something heard on channel n */
    int32_t best;                               /* strongest signal as the chip gives it */
    uint32_t open_ok, scan_ok, done;            /* 0x100 | low byte of the chip's code */
    uint32_t other_first, other_last;           /* 0x100 | number of a message that is not known here */
    uint32_t net[32][2];                        /* to count each network once */
    struct wcn_aps *aps;                        /* 0, or the list for iOS */
    uint32_t cmd, answer;                       /* the command that is waited for; 0x100 | code of its answer */
    int32_t signal;                             /* the connection's, dBm, from the last answer to MSG_SIGNAL; 0 = none */
    uint32_t joined, left;                      /* 0x100 | status; 0x10000 | reason */
    uint32_t logins, login1;                    /* login frames; those that are the first key message */
    struct wcn_logins *login;                   /* 0, or where login frames go */
    void (*data)(const volatile uint32_t *p, uint32_t o, uint32_t n);       /* 0, or who takes all other frames */
    uint8_t rsn[2 + 64];                        /* what the chip told the network about ciphers, needed for the login */
};

/* the received data is in strongly ordered memory: only aligned words are read there */
static uint32_t wcn_b(const volatile uint32_t *p, uint32_t o) { return p[o >> 2] >> (8u * (o & 3u)) & 0xffu; }
static uint32_t wcn_h(const volatile uint32_t *p, uint32_t o) { return wcn_b(p, o) | wcn_b(p, o + 1u) << 8; }

#include "wcn_ap.h"

static void wcn_scan_frame(struct wcn_seen *s, const volatile uint32_t *p, uint32_t o, uint32_t n)
{
    uint32_t i, a, b, ch, len;
    int32_t sig;
    if (n < 8u)
        return;
    ch = wcn_h(p, o + 2u);
    sig = (int16_t)wcn_h(p, o + 4u);
    len = wcn_h(p, o + 6u);
    if (wcn_b(p, o) == 1u)              /* this firmware ends a scan so, not with EV_SCAN_DONE (Run 193) */
        s->done = 1;
    if (wcn_b(p, o) != 0 || len < 37u || len + 8u > n)
        return;
    if (!s->frames || sig > s->best)
        s->best = sig;
    s->frames++;
    if (ch && ch < 15u)
        s->channels |= 1u << ch;
    if (s->aps)
        wcn_ap_take(s->aps, p, o + 8u, len, ch, sig);
    o += 8u + 16u;                      /* the sender's network address in the 802.11 head */
    a = wcn_h(p, o) | wcn_h(p, o + 2u) << 16;
    b = wcn_h(p, o + 4u);
    for (i = 0; i < s->nets; i++)
        if (s->net[i][0] == a && s->net[i][1] == b)
            return;
    if (s->nets < 32u) {
        s->net[s->nets][0] = a;
        s->net[s->nets++][1] = b;
    }
}

/* the result of joining: 1, again?, status, length of the address, address, length and parts of our own request */
static void wcn_join_frame(struct wcn_seen *s, const volatile uint32_t *p, uint32_t o, uint32_t n)
{
    uint32_t i, k, len, end = o + n;
    if (n < 3u || wcn_b(p, o) != 1u)
        return;
    s->rsn[0] = 0;
    if (n >= 6u && !wcn_b(p, o + 2u) && (k = wcn_h(p, o + 3u)) <= 8u && 6u + k <= n) {
        i = o + 6u + k;
        len = wcn_b(p, i - 1u);
        for (end = i + len < end ? i + len : end; i + 2u <= end; i += 2u + len) {
            len = wcn_b(p, i + 1u);
            if (i + 2u + len > end)
                break;
            if (wcn_b(p, i) == 48u && len <= 64u)
                for (k = 0; k < 2u + len; k++)
                    s->rsn[k] = (uint8_t)wcn_b(p, i + k);
        }
    }
    s->joined = 0x100u | wcn_b(p, o + 2u);
}

/* n bytes at o in the chip's memory to dst, each word read only once */
static void wcn_copy(uint8_t *dst, const volatile uint32_t *p, uint32_t o, uint32_t n)
{
    uint32_t i, v = 0;
    for (i = 0; i < n; i++, o++) {
        if (!i || !(o & 3u))
            v = p[o >> 2];
        dst[i] = (uint8_t)(v >> (8u * (o & 3u)));
    }
}

/* one received Ethernet frame: login frames for the key exchange, the others for iOS */
static void wcn_data_frame(struct wcn_seen *s, const volatile uint32_t *p, uint32_t o, uint32_t n)
{
    if (n < 18u)
        return;
    if (wcn_h(p, o + 12u) != 0x8e88u) {
        if (s->data)
            s->data(p, o, n);
        return;
    }
    s->logins++;
    /* key message, wants an answer, not signed: the first of four */
    if (n >= 21u && wcn_b(p, o + 15u) == 3u && wcn_b(p, o + 20u) & 0x80u && !(wcn_b(p, o + 19u) & 1u))
        s->login1++;
    if (s->login && n <= sizeof(s->login->f[0]) && s->login->n < WCN_LOGINS) {
        struct wcn_logins *l = s->login;
        uint32_t i;
        for (i = 0; i < n; i++)
            l->f[l->n][i] = (uint8_t)wcn_b(p, o + i);
        l->len[l->n++] = n;
    }
}

/* one block from channel 8 or 9 with several messages */
static void wcn_take(struct wcn_seen *s, const volatile uint32_t *p, uint32_t n)
{
    uint32_t o = 8u, type, sub, len;
    while (o + 4u <= n) {
        type = wcn_b(p, o) & 0x7fu;
        sub = wcn_b(p, o + 1u);
        len = wcn_h(p, o + 2u);
        if (type == 0x7fu || sub == 0xffu || len > n - o - 4u)
            return;
        s->messages++;
        if (type == 1u) {
            uint32_t code = 0x100u | (len ? wcn_b(p, o + 4u) : 0);
            if (sub == s->cmd)
                s->answer = code;
            if (sub == MSG_SIGNAL) {    /* 4 bytes, then signal and noise, 16 bits each; Samsung's driver uses the low bytes */
                s->signal = len >= 8u ? (int8_t)wcn_b(p, o + 8u) : 0;
                if (s->signal > -10 || s->signal < -110)
                    s->signal = 0;
            }
            if (sub == MSG_OPEN)
                s->open_ok = code;
            if (sub == MSG_SCAN)
                s->scan_ok = code;
        } else if (type == 0 && sub == EV_SCAN_DONE)
            s->done = 1;
        else if (type == 0 && sub == EV_SCAN_FRAME)
            wcn_scan_frame(s, p, o + 4u, len);
        else if (type == 0 && sub == EV_JOIN)
            wcn_join_frame(s, p, o + 4u, len);
        else if (type == 0 && sub == EV_LEFT)
            s->left = 0x10000u | (len >= 2u ? wcn_h(p, o + 4u) : 0);
        else if (type == 2u) {          /* data: sub = bytes in front of the frame */
            if (sub <= len)
                wcn_data_frame(s, p, o + 4u + sub, len - sub);
        } else if (type > 2u)
            return;
        else {
            s->other_last = 0x100u | sub;
            if (!s->other_first)
                s->other_first = s->other_last;
        }
        o += 4u + ((len + 3u) & ~3u);
    }
}
