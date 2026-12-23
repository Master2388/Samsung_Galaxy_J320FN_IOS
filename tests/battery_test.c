/* Host test for the battery sums in tools/xnushim_j3/battery.c. */
#define J3_HOST_TEST
#include "../tools/xnushim_j3/battery.c"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    int32_t mv, last = 0;
    assert(j3_bat_mv(J3_FGU_4200MV) == 4200 && j3_bat_mv(0) == 0);
    assert(j3_bat_ma(8192) == 0);
    /* Samsung's kernel computes 2774 steps per ampere from this phone's calibration */
    assert(j3_bat_ma(8192 + 2774) == 1000 && j3_bat_ma(8192 - 1387) == -500);
    assert(j3_bat_percent(4285, 0) == 100 && j3_bat_percent(4400, 0) == 100);
    assert(j3_bat_percent(3838, 0) == 50 && j3_bat_percent(3400, 0) == 0);
    assert(j3_bat_percent(3000, 0) == 0);
    /* same battery: sagging under load, lifted while charging */
    assert(j3_bat_percent(3838 - 115, -500) == 50 && j3_bat_percent(3838 + 230, 1000) == 50);
    for (mv = 3300; mv <= 4350; mv++) {
        int32_t p = j3_bat_percent(mv, 0);
        assert(p >= last && p <= 100);
        last = p;
    }
    puts("battery OK");
    return 0;
}
