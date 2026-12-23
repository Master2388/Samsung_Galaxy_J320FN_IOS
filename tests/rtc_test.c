/* Host test for tools/xnushim_j3/rtc.c. */
#define J3_HOST_TEST
#include "../tools/xnushim_j3/rtc.c"
#include <assert.h>
#include <stdio.h>
#include <time.h>
int main(void)
{
    struct tm a = { .tm_year = 126, .tm_mon = 11, .tm_mday = 24, .tm_hour = 13, .tm_min = 5, .tm_sec = 59 };
    struct tm b = { .tm_year = 115, .tm_mday = 1 }, c = { .tm_year = 126, .tm_mon = 11, .tm_mday = 23 };
    time_t want = timegm(&a), start = timegm(&b), t;
    assert(start == RTC_EPOCH && timegm(&c) == TIME_MIN);
    assert(j3_rtc_decode((uint32_t)((want - start) / 86400), 13, 5, 59) == (uint32_t)want);
    for (t = TIME_MIN; t < TIME_MAX; t += 86399 * 7) {
        struct tm g = *gmtime(&t);
        assert(j3_rtc_decode((uint32_t)((t - start) / 86400), (uint32_t)g.tm_hour, (uint32_t)g.tm_min, (uint32_t)g.tm_sec) == (uint32_t)t);
    }
    assert(j3_rtc_decode(0, 3, 0, 0) == TIME_MIN);          /* reset: 2015 */
    assert(j3_rtc_decode(0xffff, 0, 0, 0) == TIME_MIN);
    assert(j3_rtc_decode(4400, 24, 0, 0) == TIME_MIN && j3_rtc_decode(4400, 0, 60, 0) == TIME_MIN);
    assert(32767u * 15625u >> 9 < 1000000u);
    puts("rtc OK");
    return 0;
}
