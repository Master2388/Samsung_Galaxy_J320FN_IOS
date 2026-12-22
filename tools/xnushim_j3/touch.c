/*
 * IST3038C touchscreen on SPRD I2C1 (0x70600000, address 0x50), polled.
 *
 * NOT HOOKED UP YET: compiled and host-tested only, never run on the phone.
 * Register use and message format follow the GPL Samsung kernel for this phone:
 * drivers/i2c/busses/i2c-sprd.c and drivers/input/touchscreen/ist30xxc/.
 *
 * The chip needs vddsim2 (3.0 V, on the ADI PMIC) and must have been told to scan; both are
 * still to be done here.  Every wait is bounded, so a missing chip cannot hang the kernel.
 */
#include <stdint.h>

#define TP_MAX 10u
struct j3_touch { uint8_t id, down; uint16_t x, y; };

#define IST_ADDR       0x50u
#define IST_INTR_MSG   0xb00b0104u /* (0x800b << 16) | 0x30000100 | 0x04 */
#define IST_COORD      0xb00b0108u
#define IST_BURST      (1u << 27)
#define IST_INTR_STATUS 0x00000c00u /* both bits set in a touch report */

/* Decode the interrupt message plus one word per finger.  Returns the finger count, or -1 if
 * the message is not a touch report (0, all ones, chip exception, calibration, bad count). */
int j3_touch_decode(const uint32_t *msg, struct j3_touch *out)
{
    uint32_t m = msg[0], n = (m >> 12) & 0xfu, i;
    if (m == 0u || m == 0xffffffffu || (m & 0xffffff00u) == 0xe11ce900u)
        return -1;
    if ((m & IST_INTR_STATUS) != IST_INTR_STATUS || n > TP_MAX)
        return -1;
    for (i = 0; i < n; i++) {
        uint32_t f = msg[1 + i];
        out[i].y = (uint16_t)(f & 0xfffu);          /* bits 11:0 */
        out[i].x = (uint16_t)((f >> 12) & 0xfffu);  /* bits 23:12; 27:24 is the area */
        out[i].id = (uint8_t)(f >> 28);             /* 1..10 */
        out[i].down = (uint8_t)(out[i].id && ((m >> (out[i].id - 1u)) & 1u));
        if (out[i].id == 0u || out[i].id > TP_MAX || out[i].x >= 720u || out[i].y >= 1280u)
            return -1;
    }
    return (int)n;
}

#ifndef J3_HOST_TEST
#define I2C1_PA      0x70600000u
#define AP_APB_PA    0x71300000u
#define I2C1_EB      (1u << 9)      /* in AP_APB_EB, offset 0 */
#define AP_APB_SET   0x1000u        /* write-one-to-set alias */
#define I2C_CTL      0x00u
#define I2C_CMD      0x04u
#define CTL_INT      (1u << 0)
#define CTL_IE       (1u << 3)      /* the status bit is only raised with this set */
#define CTL_EN       (1u << 4)
#define CMD_INT_ACK  (1u << 0)
#define CMD_TX_ACK   (1u << 1)      /* set = NAK, on the last byte read */
#define CMD_WRITE    (1u << 2)
#define CMD_READ     (1u << 3)
#define CMD_STOP     (1u << 4)
#define CMD_START    (1u << 5)
#define CMD_ACK      (1u << 6)      /* set = no acknowledge received */
#define CMD_BUSY     (1u << 7)

typedef uintptr_t (*tp_io_map_t)(uintptr_t, uint32_t);
#define tp_io_map ((tp_io_map_t)0x800c0bf5) /* ml_io_map, Thumb */

extern uintptr_t gpt0;
static uintptr_t i2c;
static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static inline uint32_t ticks(void) { return ~rd(gpt0 + 0x30u); } /* 32.768 kHz, counts down */

/* Wait up to about 5 ms for (reg & mask) to become set or clear. */
static int tp_wait(uint32_t reg, uint32_t mask, int set)
{
    uint32_t t0 = ticks();
    do {
        if (!!(rd(i2c + reg) & mask) == set)
            return 0;
    } while (ticks() - t0 < 165u);
    return -1;
}

static int tp_cmd(uint32_t cmd)
{
    wr(i2c + I2C_CMD, cmd);
    if (tp_wait(I2C_CTL, CTL_INT, 1) || tp_wait(I2C_CMD, CMD_BUSY, 0))
        return -1;
    wr(i2c + I2C_CMD, (rd(i2c + I2C_CMD) & 0xff00u) | CMD_INT_ACK);
    return 0;
}

/* Read n big-endian words from a 32-bit chip address. */
static int tp_read(uint32_t reg, uint32_t *out, uint32_t n)
{
    uint32_t i, k;
    if (!i2c)
        return -1;
    wr(i2c + I2C_CTL, rd(i2c + I2C_CTL) | CTL_EN | CTL_IE);
    if (tp_cmd((IST_ADDR << 9) | CMD_START | CMD_WRITE) || tp_wait(I2C_CMD, CMD_ACK, 0))
        goto fail;
    for (i = 0; i < 4u; i++)
        if (tp_cmd(((reg >> (24u - 8u * i)) & 0xffu) << 8 | CMD_WRITE) || tp_wait(I2C_CMD, CMD_ACK, 0))
            goto fail;
    if (tp_cmd((IST_ADDR << 9 | 0x100u) | CMD_START | CMD_WRITE) || tp_wait(I2C_CMD, CMD_ACK, 0))
        goto fail;
    for (i = 0; i < n; i++) {
        uint32_t w = 0;
        for (k = 0; k < 4u; k++) {
            int last = i == n - 1u && k == 3u;
            if (tp_cmd(CMD_READ | (last ? CMD_STOP | CMD_TX_ACK : 0u)))
                goto fail;
            w = w << 8 | ((rd(i2c + I2C_CMD) >> 8) & 0xffu);
        }
        out[i] = w;
    }
    return 0;
fail:
    wr(i2c + I2C_CMD, CMD_STOP);
    return -1;
}

int j3_touch_init(void)
{
    uintptr_t apb = tp_io_map(AP_APB_PA, 0x2000u);
    uintptr_t v = tp_io_map(I2C1_PA, 0x1000u);
    if (!apb || !v)
        return -1;
    wr(apb + AP_APB_SET, I2C1_EB);
    __asm__ volatile("dsb" ::: "memory");
    i2c = v;
    return 0;
}

/* Returns the finger count, 0 for none, -1 for no valid report. */
int j3_touch_poll(struct j3_touch *out)
{
    uint32_t msg[1 + TP_MAX], n;
    if (tp_read(IST_INTR_MSG, msg, 1))
        return -1;
    n = (msg[0] >> 12) & 0xfu;
    if (n > TP_MAX || (n && tp_read(IST_COORD | IST_BURST, msg + 1, n)))
        return -1;
    return j3_touch_decode(msg, out);
}
#endif
