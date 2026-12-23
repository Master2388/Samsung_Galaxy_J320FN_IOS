/*
 * Date and time from the power chip's clock (SC2723), reading only.
 *
 * It counts seconds, minutes, hours and days since 1 January 2015, UTC: CONFIG_RTC_START_YEAR and
 * drivers/rtc/rtc-sprd.c in the GPL Samsung kernel for this phone.  iOS asks once while it starts
 * (IOKitInitializeTime) and then keeps time itself.  Changes made in iOS are not written back yet.
 */
#include <stdint.h>

#define RTC_EPOCH 1420070400u           /* 2015-01-01 */
#define TIME_MIN  1797984000u           /* 2026-12-23: an earlier reading means that the clock was reset */
#define TIME_MAX  2145916800u           /* 2038-01-01 */

/* Seconds since 1970, or TIME_MIN if the clock holds nothing usable. */
uint32_t j3_rtc_decode(uint32_t day, uint32_t hour, uint32_t min, uint32_t sec)
{
    uint32_t t;
    day &= 0xffffu; hour &= 0x1fu; min &= 0x3fu; sec &= 0x3fu;
    if (hour > 23u || min > 59u || sec > 59u || day > (TIME_MAX - RTC_EPOCH) / 86400u)
        return TIME_MIN;
    t = RTC_EPOCH + ((day * 24u + hour) * 60u + min) * 60u + sec;
    return t < TIME_MIN || t >= TIME_MAX ? TIME_MIN : t;
}

#ifndef J3_HOST_TEST
#define PMIC_RTC 0x80u                  /* +0 seconds, +4 minutes, +8 hours, +0xc days */
extern int j3_pmic_map(void);          /* touch.c: this runs before the touch driver starts */
extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern uintptr_t gpt0;

static uint32_t rtc_now(void)
{
    uint32_t v[4], again, i, n;
    if (j3_pmic_map())
        return TIME_MIN;
    for (n = 0; n < 4u; n++) {          /* again if the seconds moved on in between */
        for (i = 0; i < 4u; i++)
            if (j3_pmic_read(PMIC_RTC + 4u * i, &v[i]))
                return TIME_MIN;
        if (!j3_pmic_read(PMIC_RTC, &again) && again == v[0])
            return j3_rtc_decode(v[3], v[2], v[1], v[0]);
    }
    return TIME_MIN;
}

int exy_get_utc_time(void *self, uint32_t *sec, uint32_t *usec)
{
    static uint32_t base, t0;
    uint32_t now = ~*(volatile uint32_t *)(gpt0 + 0x30u), t;
    (void)self;
    if (!base) {
        base = rtc_now();
        t0 = now;
    }
    t = now - t0;                       /* 32768 Hz; good for 36 hours after the first call */
    if (sec)
        *sec = base + (t >> 15);
    if (usec)
        *usec = (t & 0x7fffu) * 15625u >> 9;
    return 0;
}
#endif
