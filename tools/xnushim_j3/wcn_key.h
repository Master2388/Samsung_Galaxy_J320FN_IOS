/* The WPA2 key exchange of a login with a password (wifi.c; tests/wcn_test.c), after m0xnu's wifi_process_eapol (GPL-3.0).
 * Four messages: 1 the network's random number, 2 ours, signed, 3 the group key, signed and encrypted, 4 our answer.  Then the
 * chip gets the keys.  Later the network may send a new group key.  Keys never leave the kernel and are not logged.
 * Include after wcn_msg.h. */
#include "wifi_wpa.h"
#define KEY_FRAME       512u            /* longest login message that is kept */
#define KEY_SEND        1u              /* what wcn_key() asks for: send out[], then give the chip the ... */
#define KEY_PAIR        2u              /* key for this connection */
#define KEY_GROUP       4u              /* key for messages to all */

struct wcn_key {
    uint8_t pmk[32], ptk[48], own[6], ap[6], anonce[32], snonce[32], replay[8];
    uint8_t rsn[66], want[66];          /* cipher lists: ours as the chip sent it, the network's from the scan */
    uint8_t group[32], group_len, group_id, group_seq[8];
    uint8_t first, done, counted;       /* message 1 seen; connected; replay[] is valid */
    uint32_t bad;                       /* last reason for a refusal, for join_step: 0x44 to 0x47 */
};

static void wcn_wipe(void *p, uint32_t n)
{
    volatile uint8_t *b = p;
    while (n--)
        *b++ = 0;
}

static int wcn_same(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    uint32_t i, x = 0;
    for (i = 0; i < n; i++)
        x |= a[i] ^ b[i];
    return !x;
}

/* the head of an answer: Ethernet, key message, counter of the question; returns its length with n bytes of content */
static uint32_t wcn_key_head(const struct wcn_key *k, uint8_t *f, const uint8_t *q, uint32_t info, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < 14u + 99u; i++)
        f[i] = 0;
    for (i = 0; i < 6u; i++) {
        f[i] = k->ap[i];
        f[6u + i] = k->own[i];
    }
    f[12] = 0x88;
    f[13] = 0x8e;
    f[14] = 1;
    f[15] = 3;
    f[16] = (uint8_t)((95u + n) >> 8);
    f[17] = (uint8_t)(95u + n);
    f[18] = q[4];
    f[19] = (uint8_t)(info >> 8);
    f[20] = (uint8_t)info;
    for (i = 0; i < 8u; i++)
        f[23u + i] = q[9u + i];
    f[111] = (uint8_t)(n >> 8);
    f[112] = (uint8_t)n;
    return 14u + 99u + n;
}

static void wcn_key_sign(const struct wcn_key *k, uint8_t *f, uint32_t n)
{
    uint8_t mic[20];
    uint32_t i;
    wpa_hmac_sha1(k->ptk, 16u, f + 14, n - 14u, mic);
    for (i = 0; i < 16u; i++)
        f[14u + 81u + i] = mic[i];
}

/* group key and cipher list in the decrypted content of message 3, or in a new group key message; 0 = usable */
static uint32_t wcn_key_content(struct wcn_key *k, const uint8_t *q, uint32_t n, int third)
{
    uint8_t plain[320];
    uint32_t p, i, len, at = 0, got = 0, rsn = 0, bad = 0;
    if (n < 24u || n > sizeof(plain) || wpa_aes_unwrap(k->ptk + 16, q + 99, n, plain))
        return 0x46u;
    n -= 8u;
    for (p = 0; p + 2u <= n; p += 2u + len) {
        len = plain[p + 1u];
        if ((plain[p] == 0xddu && !len) || p + 2u + len > n)
            break;
        if (plain[p] == 48u && len <= 64u && !rsn) {
            rsn = 1;
            if (k->want[0] && (k->want[1] != len || !wcn_same(k->want, plain + p, 2u + len)))
                bad = 0x47u;            /* not what the network told everybody: somebody is in between */
        }
        if (plain[p] == 0xddu && (len == 22u || len == 38u) && !plain[p + 2u] && plain[p + 3u] == 0x0fu &&
            plain[p + 4u] == 0xacu && plain[p + 5u] == 1u) {
            at = p + 8u;
            got = len - 6u;
        }
    }
    if (!got || (third && k->want[0] && !rsn))
        bad = bad ? bad : 0x46u;
    if (!bad) {
        k->group_len = (uint8_t)got;
        k->group_id = plain[at - 2u] & 3u;
        for (i = 0; i < got; i++)       /* TKIP: the chip wants the two signing keys the other way round, as from Linux */
            k->group[i] = plain[at + (got == 32u && i >= 16u ? i ^ 8u : i)];
        for (i = 0; i < 8u; i++)
            k->group_seq[i] = q[65u + i];
    }
    wcn_wipe(plain, sizeof(plain));
    return bad;
}

/* One received Ethernet frame f with n bytes (is changed).  Returns KEY_ flags; with KEY_SEND the answer is in out[], *len bytes,
 * at most 14 + 99 + 66. */
static uint32_t wcn_key(struct wcn_key *k, uint8_t *f, uint32_t n, uint8_t *out, uint32_t *len)
{
    uint8_t *q = f + 14, was[16], mic[20];
    uint32_t i, all, info, content, e;
    int newer = 0;
    if (n < 14u + 99u || n > KEY_FRAME || f[12] != 0x88u || f[13] != 0x8eu || q[1] != 3u)
        return 0;
    all = 4u + ((uint32_t)q[2] << 8 | q[3]);
    content = (uint32_t)q[97] << 8 | q[98];
    info = (uint32_t)q[5] << 8 | q[6];
    if (all > n - 14u || all < 99u || content > all - 99u || !wcn_same(f + 6, k->ap, 6) || !(info & 0x80u))
        return 0;
    if ((info & 7u) != 2u) {            /* only the kind that belongs to WPA2 with AES */
        k->bad = 0x44u;
        return 0;
    }
    if (!(info & 0x100u)) {             /* message 1; it is not signed, so never once connected */
        if (!(info & 8u) || k->done)
            return 0;
        for (i = 0; i < 32u; i++)
            k->anonce[i] = q[17u + i];
        wpa_derive_ptk(k->pmk, k->ap, k->own, k->anonce, k->snonce, k->ptk);
        k->first = 1;
        e = k->rsn[0] == 48u && k->rsn[1] <= 64u ? 2u + k->rsn[1] : 0;
        *len = wcn_key_head(k, out, q, 0x10au, e);
        for (i = 0; i < 32u; i++)
            out[14u + 17u + i] = k->snonce[i];
        for (i = 0; i < e; i++)
            out[14u + 99u + i] = k->rsn[i];
        wcn_key_sign(k, out, *len);
        return KEY_SEND;
    }
    if (!k->first)
        return 0;
    for (i = 0; i < 8u && !newer; i++) {
        newer = q[9u + i] > k->replay[i];
        if (q[9u + i] < k->replay[i])
            break;
    }
    if (k->counted && !newer)
        return 0;
    for (i = 0; i < 16u; i++) {
        was[i] = q[81u + i];
        q[81u + i] = 0;
    }
    wpa_hmac_sha1(k->ptk, 16u, q, all, mic);
    if (!wcn_same(mic, was, 16)) {
        k->bad = 0x45u;
        return 0;
    }
    if (info & 8u) {                    /* message 3 */
        if (!wcn_same(q + 17, k->anonce, 32))
            return 0;
        e = 0;
        if (!k->done) {
            if (!(info & 0x1000u) || (k->bad = wcn_key_content(k, q, content, 1))) {
                k->bad = k->bad ? k->bad : 0x46u;
                return 0;
            }
            e = KEY_PAIR | KEY_GROUP;
            k->done = 1;
        }                               /* else our answer got lost: again, but never the same keys again */
        *len = wcn_key_head(k, out, q, 0x30au, 0);
    } else {                            /* new group key */
        if (!k->done || !(info & 0x1000u) || (k->bad = wcn_key_content(k, q, content, 0)))
            return 0;
        e = KEY_GROUP;
        *len = wcn_key_head(k, out, q, 0x302u, 0);
    }
    wcn_key_sign(k, out, *len);
    for (i = 0; i < 8u; i++)
        k->replay[i] = q[9u + i];
    k->counted = 1;
    return KEY_SEND | e;
}

/* the chip's command 13: a key for the network at ap, or without ap for messages to all; returns its length */
static uint32_t wcn_key_add(uint8_t *d, const uint8_t *ap, const uint8_t *seq, uint32_t id, const uint8_t *key, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < 6u; i++)
        d[i] = ap ? ap[i] : 0;
    for (i = 0; i < 8u; i++)
        d[6u + i] = seq ? seq[i] : 0;
    d[14] = ap ? 1 : 0;
    d[15] = n == 32u ? 3 : 4;           /* TKIP or AES */
    d[16] = (uint8_t)id;
    d[17] = (uint8_t)n;
    for (i = 0; i < n; i++)
        d[18u + i] = key[i];
    return 18u + n;
}
