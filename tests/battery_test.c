/* Host test for the battery sums in tools/xnushim_j3/battery.c. */
#define J3_HOST_TEST
#include "../tools/xnushim_j3/battery.c"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    int32_t mv, last = 0;
    /* torch: this phone's registers, chip revision 9 */
    assert(j3_torch_reg(0x09, 0xe4, 3, 1, 9, 0x1e4) == 0xe5 && j3_torch_reg(0x09, 0xe4, 3, 0, 9, 0x1e4) == 0xe1);
    assert(j3_torch_reg(0x09, 0xe4, 3, 1, 4, 0x1e4) == 0xe1 && j3_torch_reg(0x09, 0xe5, 0, 1, 9, 0x1e4) == 0xe4);
    assert(j3_torch_reg(0x12, 0xf3, 1, 0, 9, 0) == 0xe0 && j3_torch_reg(0x12, 0x13, 99, 0, 9, 0) == 9);
    assert(j3_torch_reg(0x0f, 0x1a, 1, 0, 9, 0) == 0x09 && j3_torch_reg(0x0f, 0x1a, 0, 0, 9, 0) == 0x08);
    assert(j3_torch_reg(0x14, 0x2a, 1, 0, 9, 0) == 0x25 && j3_torch_reg(0x13, 0x77, 1, 0, 9, 0) == 0x77);
    assert(j3_bat_mv(J3_FGU_4200MV) == 4200 && j3_bat_mv(0) == 0);
    assert(j3_bat_ma(8192) == 0);
    /* Samsung's kernel computes 2774 steps per ampere from this phone's calibration */
    assert(j3_bat_ma(8192 + 2774) == 1000 && j3_bat_ma(8192 - 1387) == -500);
    assert(j3_bat_percent(4285, 0) == 100 && j3_bat_percent(4400, 0) == 100);
    assert(j3_bat_percent(3838, 0) == 50 && j3_bat_percent(3400, 0) == 0);
    assert(j3_bat_percent(3000, 0) == 0);
    {   /* empty: only below the limit, for 30 s, without a charger; a short load or a wrong reading does not count */
        struct bat_guard g = {0};
        int i;
        for (i = 0; i < 1000; i++)
            assert(!j3_bat_guard(&g, 3401, 0, 5000, 0) && !j3_bat_guard(&g, 3300, -500, 5000, 0));
        for (i = 0; i < 1000; i++)
            assert(!j3_bat_guard(&g, 0, 0, 5000, 0) && !j3_bat_guard(&g, 3000, 0, 5000, ST_VBUS));
        for (i = 0; i < 1000; i++)      /* five low readings, then a good one */
            assert(!j3_bat_guard(&g, i % 6 == 5 ? 3500 : 3200, 0, 5000, 0));
        g = (struct bat_guard){0};
        assert(!j3_bat_guard(&g, 3300, 0, 0xffffffffu, 0));     /* one reading is never enough */
        for (i = 1; i < 5; i++)
            assert(j3_bat_guard(&g, 3300, 0, 20000, 0) == (i == 4));
        for (i = 0; i < 100; i++)       /* stays, but the power goes off only when it is really low */
            assert(j3_bat_guard(&g, 3390, 0, 5000, 0) == 1 && j3_bat_guard(&g, 3260, 0, 5000, 0) == 1);
        for (i = 0; i < 12; i++)
            assert(j3_bat_guard(&g, 3200, 0, 5000, 0) == (i == 11 ? 2u : 1u));
        assert(j3_bat_guard(&g, 3200, 300, 5000, ST_VBUS) == 0 && j3_bat_guard(&g, 3200, 0, 5000, 0) == 0);
    }
    /* same battery: sagging under load, lifted while charging */
    assert(j3_bat_percent(3838 - 115, -500) == 50 && j3_bat_percent(3838 + 230, 1000) == 50);
    for (mv = 3300; mv <= 4350; mv++) {
        int32_t p = j3_bat_percent(mv, 0);
        assert(p >= last && p <= 100);
        last = p;
    }
    {
        struct bat_level l = {0};
        int32_t i, p = 0, q;
        assert(j3_bat_level(&l, 4000, 0, 5000, 0) == j3_bat_percent(4000, 0));
        /* 400 mA for one hour (720 polls) takes about 400/2600 = 15 %, whatever the voltage does */
        struct bat_level d = {0};
        q = j3_bat_level(&d, 3900, -400, 5000, 0);
        for (i = 0; i < 720; i++) {
            int32_t mv = 3900 - i * 110 / 720;
            p = j3_bat_level(&d, mv, -400, 5000, 0);
            assert(p <= q && q - p <= 1);
            q = p;
        }
        assert(j3_bat_percent(3900, -400) - p >= 11 && j3_bat_percent(3900, -400) - p <= 26);
        /* unplugging: Run 154's readings must not make it jump */
        struct bat_level r = {0};
        assert(j3_bat_level(&r, 4316, 29, 5000, 0x904) == 100);
        for (i = 0; i < 24; i++)
            p = j3_bat_level(&r, 4118, -336, 5000, 0x008);
        assert(p >= 97 && p <= 100);
        for (i = 0; i < 24; i++) {      /* USB again: does not fall */
            q = j3_bat_level(&r, 4314, 89, 5000, 0x804);
            assert(q >= p);
            p = q;
        }
        /* never 0, never above 100, no overflow */
        struct bat_level e = {0};
        for (i = 0; i < 5000; i++) {
            p = j3_bat_level(&e, 3000, -2000, 20000, 0);
            assert(p >= 0 && p <= 100 && (i < 1 || p >= 1));
        }
        for (i = 0; i < 5000; i++)
            assert((p = j3_bat_level(&e, 4400, 2000, 20000, 0x804)) >= 1 && p <= 100);
        assert(p == 100);
    }
    puts("battery OK");
    return 0;
}
