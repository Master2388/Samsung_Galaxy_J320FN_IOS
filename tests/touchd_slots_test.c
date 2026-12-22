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
    /* Run 143: a whole slide between two looks must still end where the finger lifted */
    struct rep r[12]; struct finger f = {0}; int sent = 0;
    memset(s, 0, sizeof s);
    for (int i = 0; i < 12; i++) r[i] = (struct rep){1000 + 12 * i, 0x1c01, 1u << 28 | (60 + 58 * i) << 12 | 1180, 1};
    r[11] = (struct rep){1132, 0x0c000c00, 0, 0};
    for (int i = 0; i < 12; i++) if (replay_send(r, 12, i)) {
        int n = replay_fingers(&r[i], &f); CHECK(n >= 0); slots_update(s, &f, n); sent++;
        if (i == 0) CHECK(s[0].down && s[0].x == 60);
        if (i == 10) CHECK(s[0].down && s[0].x == 640 && s[0].y == 1180);
    }
    CHECK(sent == 3 && !s[0].down && s[0].x == 640);
    r[0].n = 2; CHECK(replay_fingers(&r[0], &f) == -1);
    r[0].n = ~0u; CHECK(replay_fingers(&r[0], &f) == -1);
    CHECK(ms_ticks(1000) == 32768 && ms_ticks(125) == 4096 && ms_ticks(3600000) == 117964800u);
    puts("touchd slots OK");
    return 0;
}
