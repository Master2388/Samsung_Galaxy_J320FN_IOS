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
    CHECK(sizeof(struct btn_share) <= 0x40);
    puts("buttons OK");
    return 0;
}
