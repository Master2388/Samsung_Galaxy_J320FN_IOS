/* SDIO words and packets for the Wi-Fi chip (wifi.c; tests/wcn_test.c). */
#define CMD52(write, func, addr, data)  ((uint32_t)(write) << 31 | (uint32_t)(func) << 28 | (uint32_t)(addr) << 9 | (data))
/* byte mode, 1 to 511 bytes, the address goes up */
#define CMD53(write, func, addr, count) ((uint32_t)(write) << 31 | (uint32_t)(func) << 28 | 1u << 26 | (uint32_t)(addr) << 9 | (count))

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

/* Packet for the first program, numbers low byte first: length, command, checksum of the data, checksum of these three,
 * data.  This one asks for the chip's number: command 12, four empty bytes that its data checksum leaves out. */
static uint32_t wcn_ask_chip(uint8_t *p)
{
    uint32_t i;
    wcn_le(p, 4u);
    wcn_le(p + 2, 12u);
    wcn_le(p + 4, wcn_fold(p, 0));
    wcn_le(p + 6, wcn_fold(p, 6u));
    for (i = 8; i < 12u; i++)
        p[i] = 0;
    return 12u;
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
