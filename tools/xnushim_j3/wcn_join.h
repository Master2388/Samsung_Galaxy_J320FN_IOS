/* Joining a network (wifi.c; tests/wcn_test.c): what iOS asks for, what the chip is told, what it reports.  The commands and
 * their order are those of drivers/net/wireless/sc2331 (GPL-2.0), wlan_cfg80211.c; the request's layout is from m0xnu (GPL-3.0).
 * Include after wcn_msg.h. */
#define MSG_AUTH        5u
#define MSG_WPA         6u
#define MSG_PAIRWISE    7u
#define MSG_GROUP       8u
#define MSG_AKM         9u
#define MSG_CHANNEL     10u
#define MSG_BSSID       11u
#define MSG_ESSID       12u
#define MSG_KEY_ADD     13u
#define MSG_KEY_USE     15u
#define MSG_DISCONNECT  16u
#define MSG_PSK         24u
#define TKIP            3u
#define CCMP            4u
#define JOIN_REQ        104u            /* so much of the request is read; the last 32 bytes are the key (PMK) */
#define FRAME_MAX       200u            /* login frames */
#define NET_MAX         1514u           /* iOS's frames: 1500 bytes and the Ethernet head */

struct wcn_want {
    uint8_t ssid[32], bssid[6], ssid_len, channel, group, key_len;
    uint8_t rsn[66];                    /* the network's cipher list, to compare with message 3; [0] = 0: too long */
    uint32_t auth;                      /* iOS's flags: high half = kind of WPA */
};

/* iOS's request 20, all but the key itself; 0 = usable, else the step to show */
static uint32_t wcn_want(struct wcn_want *t, const uint8_t *d, uint32_t whole)
{
    uint32_t i, n = d[12];
    t->auth = d[6] | (uint32_t)d[7] << 8 | (uint32_t)d[8] << 16 | (uint32_t)d[9] << 24;
    t->ssid_len = (uint8_t)n;
    t->key_len = d[60];
    if (!n || n > 32u || d[13] || d[14] || d[15])
        return 2;
    for (i = 0; i < 32u; i++)
        t->ssid[i] = i < n ? d[16u + i] : 0;
    for (i = 0; i < 6u; i++)
        t->bssid[i] = d[48u + i];
    if (!(t->auth >> 16 & 0x818u))
        return 3;                       /* not WPA2 with a password */
    return whole < 104u || d[60] != 32u || d[61] || d[62] || d[63] ? 4u : 0;
}

/* channel, address and ciphers from the list of the last scan; 0 = found */
static uint32_t wcn_find(struct wcn_want *t, const struct wcn_aps *l)
{
    const struct wcn_ap *a, *best = 0;
    uint32_t i, k, n, o, any = 0;
    for (i = 0; i < 6u; i++)
        any |= t->bssid[i];
    for (k = 0; k < l->n; k++) {
        a = &l->ap[k];
        for (i = 0; any && i < 6u && a->bssid[i] == t->bssid[i]; i++)
            ;
        if (any && i == 6u) {
            best = a;
            break;
        }
        for (i = 0; a->ssid_len == t->ssid_len && i < t->ssid_len && a->ssid[i] == t->ssid[i]; i++)
            ;
        if (i == t->ssid_len && (!best || a->rssi > best->rssi))
            best = a;
    }
    if (!best)
        return 5;
    t->channel = best->channel;
    for (i = 0; i < 6u; i++)
        t->bssid[i] = best->bssid[i];
    for (o = 0; o + 2u <= best->ie_len; o += 2u + n) {
        const uint8_t *e = best->ies + o;
        n = e[1];
        if (o + 2u + n > best->ie_len)
            break;
        if (e[0] != 48u || n < 8u)
            continue;
        t->group = e[7] == 2u ? TKIP : CCMP;
        t->rsn[0] = 0;
        for (i = 0; n <= 64u && i < n + 2u; i++)
            t->rsn[i] = e[i];
        for (k = 0, i = e[8] | (uint32_t)e[9] << 8; k < i && 10u + 4u * k + 4u <= n + 2u; k++)
            if (e[10u + 4u * k + 3u] == 4u)
                return 0;
        return 6;                       /* no AES */
    }
    return 6;
}

/* the n-th command to join; returns its length, 0xffff = no more */
static uint32_t wcn_step(const struct wcn_want *t, uint32_t n, uint32_t *cmd, uint8_t *d)
{
    static const uint8_t order[10] = { MSG_WPA, MSG_AUTH, MSG_PAIRWISE, MSG_GROUP, MSG_AUTH, MSG_AKM, MSG_PSK, MSG_CHANNEL,
                                       MSG_BSSID, MSG_ESSID };
    uint32_t i;
    if (n >= 10u)
        return 0xffffu;
    *cmd = order[n];
    d[0] = d[1] = d[2] = d[3] = 0;
    switch (*cmd) {
    case MSG_WPA: d[0] = 2; return 4;   /* WPA2 */
    case MSG_AUTH: return 4;            /* open: the password comes after it */
    case MSG_PAIRWISE: d[0] = CCMP; return 4;
    case MSG_GROUP: d[0] = t->group; return 4;
    case MSG_AKM: d[0] = 1; return 4;   /* password */
    case MSG_PSK: return 2;             /* no key: the driver does the key exchange itself */
    case MSG_CHANNEL: d[0] = t->channel; return 4;
    case MSG_BSSID:
        for (i = 0; i < 6u; i++)
            d[i] = t->bssid[i];
        return 6;
    }
    d[0] = t->ssid_len;
    for (i = 0; i < t->ssid_len; i++)
        d[2u + i] = t->ssid[i];
    return 2u + t->ssid_len;
}

/* one Ethernet frame for the chip; returns the length in whole words */
static uint32_t wcn_data(uint32_t *p, const uint8_t *f, uint32_t n, uint32_t count, uint32_t seq)
{
    uint8_t *b = (uint8_t *)p;
    uint32_t i, len = MSG_HEAD + ((4u + 34u + n + 3u) & ~3u);
    for (i = 0; i < len / 4u; i++)
        p[i] = 0;
    p[0] = 1u << 8 | len << 16;
    p[1] = p[16] = 2u | n << 16;        /* type 2 = data */
    p[15] = count;
    p[17] = seq;                        /* first of 34 bytes that the chip uses itself */
    for (i = 0; i < n; i++)
        b[MSG_HEAD + 38u + i] = f[i];
    return len;
}

/* What kind of frame it is, for the log; nothing of its content: 1 asks for an IP address, 2 answer to that, 4 ARP answer,
 * 8 answer to a name question, 0x10 TCP */
static uint32_t wcn_kind(const uint8_t *f, uint32_t n)
{
    uint32_t h, from, to;
    if (n >= 42u && f[12] == 8u && f[13] == 6u)
        return f[21] == 2u ? 4u : 0;
    if (n < 34u || f[12] != 8u || f[13] || f[14] >> 4 != 4u)
        return 0;
    h = 14u + 4u * (f[14] & 15u);
    if (f[23] == 6u)
        return 0x10u;
    if (f[23] != 17u || h < 34u || h + 8u > n)
        return 0;
    from = (uint32_t)f[h] << 8 | f[h + 1u];
    to = (uint32_t)f[h + 2u] << 8 | f[h + 3u];
    return from == 68u && to == 67u ? 1u : from == 67u && to == 68u ? 2u : from == 53u ? 8u : 0;
}

/* "please begin the login" from us to the network; returns its length */
static uint32_t wcn_login_start(uint8_t *f, const uint8_t *to, const uint8_t *from)
{
    uint32_t i;
    for (i = 0; i < 6u; i++) {
        f[i] = to[i];
        f[6u + i] = from[i];
    }
    f[12] = 0x88;
    f[13] = 0x8e;
    f[14] = 1;                          /* version 1, type 1, no content */
    f[15] = 1;
    f[16] = f[17] = 0;
    return 18;
}
