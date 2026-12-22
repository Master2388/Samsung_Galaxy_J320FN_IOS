/* Host test for the finger tracking in tools/iosbin/j3touchd.c. */
#define J3_HOST_TEST
#include "../tools/iosbin/j3touchd.c"
#include <stdio.h>
#include <string.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main(void)
{
    struct finger s[TP_MAX], p[TP_MAX];
    struct finger a[] = {{1, 1, 100, 200}}, b[] = {{1, 1, 110, 200}, {3, 1, 5, 6}}, c[] = {{1, 0, 111, 201}, {3, 1, 5, 6}};
    struct finger bad[] = {{0, 1, 1, 1}, {11, 1, 1, 1}};
    memset(s, 0, sizeof s); memcpy(p, s, sizeof s);
    slots_update(s, a, 1); CHECK(finger_mask(&p[0], &s[0]) == 39); memcpy(p, s, sizeof s);
    slots_update(s, a, 1); CHECK(finger_mask(&p[0], &s[0]) == 0);
    slots_update(s, b, 2); CHECK(finger_mask(&p[0], &s[0]) == EV_POSITION && finger_mask(&p[2], &s[2]) == 39); memcpy(p, s, sizeof s);
    slots_update(s, c, 2); CHECK(finger_mask(&p[0], &s[0]) == (EV_RANGE | EV_TOUCH) && s[0].x == 111 && s[2].down); memcpy(p, s, sizeof s);
    slots_update(s, c, 0); CHECK(!s[2].down && s[2].x == 5 && s[2].y == 6 && finger_mask(&p[2], &s[2]) == 3);
    slots_update(s, bad, 2); for (int i = 0; i < 10; i++) CHECK(!s[i].down);
    puts("touchd slots OK");
    return 0;
}
