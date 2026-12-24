/* This device's ID for iOS (IOPlatformUUID), made from the storage chip's number so that it stays the same; the number cannot
 * be read back from it.  wifi.c; tests/wcn_test.c.  out: 37 bytes. */
static void host_id(const uint32_t *cid, char *out)
{
    static const char hex[] = "0123456789ABCDEF";
    uint32_t h[4], i, k, n = 0;
    uint8_t b[16];
    for (i = 0; i < 4u; i++) {
        h[i] = 0x811c9dc5u + i * 0x9e3779b9u;
        for (k = 0; k < 32u; k++) {     /* the four words, eight times over */
            h[i] = (h[i] ^ cid[(k + i) & 3u]) * 0x01000193u;
            h[i] ^= h[i] >> 15;
        }
        for (k = 0; k < 4u; k++)
            b[4u * i + k] = (uint8_t)(h[i] >> (8u * k));
    }
    b[6] = (b[6] & 0x0fu) | 0x40u;      /* form of a random UUID */
    b[8] = (b[8] & 0x3fu) | 0x80u;
    for (i = 0; i < 16u; i++) {
        if (i == 4u || i == 6u || i == 8u || i == 10u)
            out[n++] = '-';
        out[n++] = hex[b[i] >> 4];
        out[n++] = hex[b[i] & 15u];
    }
    out[n] = 0;
}
