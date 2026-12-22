/* Host test for the IST3038C message decoder in tools/xnushim_j3/touch.c. */
#define J3_HOST_TEST
#include "../tools/xnushim_j3/touch.c"
#include <stdio.h>
#define F(id, x, y) ((uint32_t)(id) << 28 | 5u << 24 | (uint32_t)(x) << 12 | (uint32_t)(y))
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main(void)
{
    struct j3_touch t[TP_MAX];
    uint32_t one[] = { 0x1c01u, F(1, 360, 640) }, two[] = { 0x2c02u, F(1, 0, 0), F(2, 719, 1279) };
    uint32_t none[] = { 0xc00u }, zero[] = { 0 }, ones[] = { 0xffffffffu }, exc[] = { 0xe11ce9ffu };
    uint32_t many[] = { 0xbc00u }, off[] = { 0x1c01u, F(1, 720, 10) }, noid[] = { 0x1c01u, F(0, 1, 1) };
    uint32_t nostat[] = { 0x1001u, F(1, 1, 1) };
    CHECK(j3_touch_decode(one, t) == 1 && t[0].id == 1 && t[0].down && t[0].x == 360 && t[0].y == 640);
    CHECK(j3_touch_decode(two, t) == 2 && !t[0].down && t[1].down && t[1].x == 719 && t[1].y == 1279);
    CHECK(j3_touch_decode(none, t) == 0);
    CHECK(j3_touch_decode(zero, t) == -1 && j3_touch_decode(ones, t) == -1);
    CHECK(j3_touch_decode(exc, t) == -1 && j3_touch_decode(many, t) == -1);
    CHECK(j3_touch_decode(off, t) == -1 && j3_touch_decode(noid, t) == -1);
    CHECK(j3_touch_decode(nostat, t) == -1);
    puts("touch decode OK");
    return 0;
}
