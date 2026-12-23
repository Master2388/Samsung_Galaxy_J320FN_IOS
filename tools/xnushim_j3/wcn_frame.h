/* Serial frames of the Wi-Fi chip's start program (wifi.c; tests/wcn_test.c):
 * 7e, command, length, data, CRC-16/0x1021, 7e.  Numbers high byte first; 7d and 7e inside become 7d, byte ^ 20. */
static uint32_t wcn_crc(const uint8_t *b, uint32_t n)
{
    uint32_t c = 0, i;
    while (n--)
        for (c ^= (uint32_t)*b++ << 8, i = 0; i < 8u; i++)
            c = (c << 1 ^ (c & 0x8000u ? 0x1021u : 0)) & 0xffffu;
    return c;
}

#define WCN_DATA 0x400u
#define WCN_WIRE (2u * (WCN_DATA + 6u) + 2u)
/* data must be at raw + 4 already, room for 2 more bytes behind it; returns the length in out */
static uint32_t wcn_pack(uint8_t *out, uint8_t *raw, uint32_t cmd, uint32_t n)
{
    uint32_t i, o = 0, c;
    raw[0] = 0; raw[1] = (uint8_t)cmd; raw[2] = (uint8_t)(n >> 8); raw[3] = (uint8_t)n;
    c = wcn_crc(raw, n + 4u);
    raw[n + 4u] = (uint8_t)(c >> 8); raw[n + 5u] = (uint8_t)c;
    out[o++] = 0x7e;
    for (i = 0; i < n + 6u; i++) {
        if (raw[i] == 0x7d || raw[i] == 0x7e) {
            out[o++] = 0x7d;
            out[o++] = raw[i] ^ 0x20;
        } else
            out[o++] = raw[i];
    }
    out[o++] = 0x7e;
    return o;
}

struct wcn_rx { uint8_t b[64]; uint32_t n, open, esc; };
/* one byte from the line; returns the length of a complete frame, its CRC checked, or 0 */
static uint32_t wcn_feed(struct wcn_rx *r, uint32_t c)
{
    uint32_t n = r->n;
    if (c == 0x7e) {
        r->n = r->esc = 0;
        r->open = 1;
        return n >= 6u && n <= sizeof(r->b) && !wcn_crc(r->b, n) && (uint32_t)(r->b[2] << 8 | r->b[3]) == n - 6u ? n : 0;
    }
    if (!r->open)
        return 0;
    if (c == 0x7d) {
        r->esc = 1;
        return 0;
    }
    if (n < sizeof(r->b))
        r->b[n] = (uint8_t)(r->esc ? c ^ 0x20u : c);
    r->n = n < sizeof(r->b) ? n + 1u : n;
    if (n >= sizeof(r->b))
        r->open = 0;                    /* too long: wait for the next mark */
    r->esc = 0;
    return 0;
}
