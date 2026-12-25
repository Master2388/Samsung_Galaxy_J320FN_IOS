/* Host test of tools/xnushim_j3/motor.h. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint32_t rtc, ctrl, fail, writes;
static uint32_t *R(uint32_t r) { assert(r == 0x808 || r == 0x8f8); return r == 0x808 ? &rtc : &ctrl; }
static int MOT_READ(uint32_t r, uint32_t *v) { *v = *R(r); return 0; }
static int MOT_WRITE(uint32_t r, uint32_t v)
{
    writes++;
    if (fail) { fail--; return -1; }
    if (r == 0x8f8 && !(v & 0x100)) assert((v & 0xff) == 0xd2 && (rtc & 0x20));     /* never on with another voltage or without clock */
    *R(r) = v;
    return 0;
}
#include "../tools/xnushim_j3/motor.h"
int main(void)
{
    rtc = 0xc8; ctrl = 0xf3e4;
    assert(motor_set(1) == 0 && rtc == 0xe8 && ctrl == 0xf0d2);         /* other bits stay */
    assert(motor_set(0) == 0 && ctrl == 0xf3d2 && rtc == 0xe8);
    writes = 0;
    assert(motor_set(1) == 0 && writes == 2);                           /* clock is on already */
    fail = 4; assert(motor_set(0) == 0 && (ctrl & 0x300) == 0x300);     /* off is tried again */
    fail = 5; assert(motor_set(0) == 3);
    fail = 1; assert(motor_set(1) == 2 && (ctrl & 0x100));
    rtc = 0; fail = 1; assert(motor_set(1) == 1 && (ctrl & 0x100));
    puts("motor ok");
    return 0;
}
