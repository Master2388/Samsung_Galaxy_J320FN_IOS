/* SDIO words and packets for the Wi-Fi chip (wifi.c; tests/wcn_test.c). */
#define CMD52(write, func, addr, data)  ((uint32_t)(write) << 31 | (uint32_t)(func) << 28 | (uint32_t)(addr) << 9 | (data))
/* byte mode, 1 to 511 bytes, the address goes up */
#define CMD53(write, func, addr, count) ((uint32_t)(write) << 31 | (uint32_t)(func) << 28 | 1u << 26 | ((uint32_t)(addr) & 0x1ffffu) << 9 | (count))
#define CMD53_BLOCKS 0x08000000u        /* the count is in blocks of 512 bytes, 1 to 511 */

static uint32_t wcn_fold(const uint8_t *b, uint32_t n)
{
    uint32_t t = 0, i;
    for (i = 0; i + 1u < n; i += 2u)
        t += b[i] | (uint32_t)b[i + 1u] << 8;
    while (t >> 16)
        t = (t & 0xffffu) + (t >> 16);
    return ~t & 0xffffu;
}

static void wcn_le(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* Packet for the first program, numbers low byte first: length, command, checksum of the data, checksum of these three;
 * the data is at p + 8 already.  Without data: four empty bytes.  Data parts (command 2) have the length's third byte
 * above the command and no checksum of the data.  As in TWRP (tools/wifi/wcnload.c).  Returns the length of it all. */
static uint32_t wcn_packet(uint8_t *p, uint32_t cmd, uint32_t n)
{
    uint32_t i;
    if (!n)
        for (n = 4u, i = 8u; i < 12u; i++)
            p[i] = 0;
    wcn_le(p, n);
    wcn_le(p + 2, cmd == 2u ? 2u | n >> 16 << 8 : cmd);
    wcn_le(p + 4, cmd == 2u ? 0 : wcn_fold(p + 8, n));
    wcn_le(p + 6, wcn_fold(p, 6u));
    return n + 8u;
}

/* sum over the file with the main firmware and the radio settings; tools/mkxnu_j3.py computes the same */
static uint32_t wcn_sum(uint32_t s, const uint32_t *b, uint32_t n)
{
    for (; n; n -= 4u)
        s = (s << 1 | s >> 31) + *b++;
    return s;
}

/* clock divider of the controller, as in emmc.c: base / (2 * (n + 1)), never faster than asked */
static uint32_t wcn_div(uint32_t base, uint32_t hz)
{
    uint32_t n = base / hz >> 1;
    if (n)
        n--;
    if (base / ((n + 1u) << 1) > hz)
        n++;
    return n > 1023u ? 1023u : n;
}
