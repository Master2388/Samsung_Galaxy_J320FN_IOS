/* List of the networks that a scan reported, for iOS (wifi.c, wifi_net.h; tests/wcn_test.c).  Include after wcn_msg.h's helpers. */
#define WCN_APS 32u
#define WCN_IES 256u
struct wcn_ap {
    uint8_t bssid[6], ssid_len, channel, ssid[32];
    int16_t rssi;
    uint16_t cap, beacon, ie_len;
    uint8_t age, pad[3];                /* scans since it was heard */
    uint8_t ies[WCN_IES];               /* only the parts that wifid needs, all whole */
};
struct wcn_aps { uint32_t n; struct wcn_ap ap[WCN_APS]; };

/* a beacon or an answer, 802.11 head first, at o, n bytes */
static void wcn_ap_take(struct wcn_aps *l, const volatile uint32_t *p, uint32_t o, uint32_t n, uint32_t ch, int32_t sig)
{
    struct wcn_ap *a = 0;
    uint32_t i, k, id, len, end = o + n, weak = 0;
    uint8_t b[6];
    if (n < 36u || (wcn_b(p, o) != 0x80u && wcn_b(p, o) != 0x50u))
        return;
    for (i = 0; i < 6u; i++)
        b[i] = (uint8_t)wcn_b(p, o + 16u + i);
    for (k = 0; k < l->n && !a; k++) {
        for (i = 0; i < 6u && l->ap[k].bssid[i] == b[i]; i++)
            ;
        if (i == 6u)
            a = &l->ap[k];
        else if (l->ap[k].rssi < l->ap[weak].rssi)
            weak = k;
    }
    if (!a) {
        if (l->n < WCN_APS)
            a = &l->ap[l->n++];
        else if (l->ap[weak].rssi < sig)
            a = &l->ap[weak];
        else
            return;
        for (i = 0; i < 6u; i++)
            a->bssid[i] = b[i];
        a->ssid_len = 0;
    }
    a->rssi = (int16_t)sig;
    a->channel = (uint8_t)(ch && ch < 15u ? ch : 1u);
    a->beacon = (uint16_t)wcn_h(p, o + 32u);
    a->cap = (uint16_t)wcn_h(p, o + 34u);
    a->age = 0;
    a->ie_len = 0;
    for (o += 36u; o + 2u <= end; o += 2u + len) {
        id = wcn_b(p, o);
        len = wcn_b(p, o + 1u);
        if (len > end - o - 2u)
            break;
        if (id == 0 && len && len <= 32u && wcn_b(p, o + 2u)) {         /* a hidden network sends no name or zeros */
            a->ssid_len = (uint8_t)len;
            for (i = 0; i < len; i++)
                a->ssid[i] = (uint8_t)wcn_b(p, o + 2u + i);
        }
        if (id == 3u && len == 1u && wcn_b(p, o + 2u) - 1u < 14u)       /* its own channel, may be heard on a neighbour */
            a->channel = (uint8_t)wcn_b(p, o + 2u);
        if (id == 0 || id == 1u || id == 3u || id == 48u || id == 50u ||
            (id == 221u && len >= 4u && wcn_h(p, o + 2u) == 0x5000u && wcn_h(p, o + 4u) == 0x01f2u))
            if (a->ie_len + 2u + len <= WCN_IES)
                for (i = 0; i < len + 2u; i++)
                    a->ies[a->ie_len++] = (uint8_t)wcn_b(p, o + i);
    }
}

/* before a scan everything gets older, afterwards what was not heard three times is dropped */
static void wcn_ap_older(struct wcn_aps *l)
{
    uint32_t i;
    for (i = 0; i < l->n; i++)
        l->ap[i].age++;
}
static void wcn_ap_drop(struct wcn_aps *l)
{
    uint32_t i, k = 0;
    for (i = 0; i < l->n; i++)
        if (l->ap[i].age < 3u) {
            if (k != i)
                l->ap[k] = l->ap[i];
            k++;
        }
    l->n = k;
}

/* iOS 9 takes the login type with the highest number, also one that it does not know.  On a network with WPA2 and WPA3 that is
 * WPA3 (8), and it gives up (Run 200).  So it is shown only types 1 and 2 (WPA2) if the network has one of them.
 * Changes the parts in place and returns their new length; a network without WPA2 stays as it is. */
static uint32_t wcn_known_logins(uint8_t *ie, uint32_t n)
{
    uint32_t o, end, at, cnt, k, i, keep, cut;
    for (o = 0; o + 2u <= n; o = end) {
        end = o + 2u + ie[o + 1u];
        if (end > n)
            break;
        if (ie[o] != 48u || end < o + 10u)
            continue;
        at = o + 10u + 4u * (ie[o + 8u] | (uint32_t)ie[o + 9u] << 8);       /* behind the ciphers */
        if (at + 2u > end)
            continue;
        cnt = ie[at] | (uint32_t)ie[at + 1u] << 8;
        if (cnt > (end - at - 2u) / 4u)
            continue;
        at += 2u;
        for (k = keep = 0; k < cnt; k++) {
            const uint8_t *t = ie + at + 4u * k;
            if (t[0] || t[1] != 0x0fu || t[2] != 0xacu || t[3] - 1u > 1u)
                continue;
            for (i = 0; i < 4u; i++)
                ie[at + 4u * keep + i] = t[i];
            keep++;
        }
        if (!keep || keep == cnt)
            continue;
        cut = 4u * (cnt - keep);
        for (i = at + 4u * keep; i + cut < n; i++)
            ie[i] = ie[i + cut];
        ie[at - 2u] = (uint8_t)keep;
        ie[at - 1u] = 0;
        ie[o + 1u] = (uint8_t)(ie[o + 1u] - cut);
        n -= cut;
        end -= cut;
    }
    return n;
}
