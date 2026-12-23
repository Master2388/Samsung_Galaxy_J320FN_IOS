/* Host test for the button decoding in tools/xnushim_j3/buttons.c. */
#define J3_HOST_TEST
#include "../tools/xnushim_j3/buttons.c"
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main(void)
{
    CHECK(j3_keys_update(0, 0x01, 0x82) == BTN_HOME);                /* home down in slot 0 */
    CHECK(j3_keys_update(BTN_HOME, 0x10, 0x02) == 0);                /* home up */
    CHECK(j3_keys_update(BTN_HOME, 0x02, 0x8002) == (BTN_HOME | BTN_VOLUP)); /* volume in slot 1 */
    CHECK(j3_keys_update(0, 0x11, 0x02) == 0 && j3_keys_update(0, 0x11, 0x82) == BTN_HOME);
    CHECK(j3_keys_update(BTN_VOLUP, 0, 0xffffffff) == BTN_VOLUP);    /* nothing happened */
    CHECK(j3_keys_update(0, 0x01, 0x92) == 0);                       /* unused row */
    CHECK(j3_eic_keys(0) == 0 && j3_eic_keys(4) == BTN_POWER && j3_eic_keys(0x404) == (BTN_POWER | BTN_VOLDN));
    CHECK(sizeof(struct btn_share) <= 0x20);
    {
        struct btn_log l = { 0, 1 };
        uint32_t h = 0;
        h = j3_keys_log(&l, h, 0, 0x01, 0x82);                      /* down */
        CHECK(h == BTN_HOME && l.changes == 2 && (l.hist & 0xff) == 0x01);
        h = j3_keys_log(&l, h, 0, 0x11, 0x82);                      /* up and down again: double press */
        CHECK(h == BTN_HOME && l.changes == 4 && (l.hist & 0xfff) == 0x101);
        h = j3_keys_log(&l, h, 0, 0x10, 0x02);                      /* up */
        CHECK(h == 0 && l.changes == 5 && (l.hist & 0xffff) == 0x1010);
        h = j3_keys_log(&l, h, 0, 0x11, 0x02);                      /* a whole press between two looks */
        CHECK(h == 0 && l.changes == 7 && (l.hist & 0xfff) == 0x010);
        h = j3_keys_log(&l, h, BTN_POWER, 0, 0);                    /* power is kept, no invented press */
        CHECK(h == 0 && l.changes == 8 && (l.hist & 0xff) == BTN_POWER);
        log_state(&l, BTN_POWER);
        CHECK(l.changes == 8);
    }
    puts("buttons OK");
    return 0;
}
