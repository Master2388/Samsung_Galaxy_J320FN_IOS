/* Vibration motor: one supply of the power chip SC2723, as sprd_vibrator_2723.c in Samsung's kernel (GPL-2.0) sets it.
 * Needs MOT_READ(reg, &v) and MOT_WRITE(reg, v), both 0 if it worked; write checks what it wrote. */
#define MOT_RTC_EN  0x808u              /* bit 5: the motor's clock */
#define MOT_CTRL    0x8f8u              /* bits 0-7 voltage, 8 off, 9 off while the phone sleeps */
#define MOT_CLK     (1u << 5)
#define MOT_VOLT    0xd2u               /* Samsung's value for this phone */
#define MOT_PD      (1u << 8 | 1u << 9)
#define MOT_MAX_MS  1000u               /* never longer in one go */

/* 0, or the step that failed: 1 clock, 2 voltage, 3 switching */
static int motor_set(int on)
{
    uint32_t v, i;
    if (on) {
        if (MOT_READ(MOT_RTC_EN, &v) || (!(v & MOT_CLK) && MOT_WRITE(MOT_RTC_EN, v | MOT_CLK)))
            return 1;
        if (MOT_READ(MOT_CTRL, &v) || MOT_WRITE(MOT_CTRL, (v & ~0xffu) | MOT_VOLT))
            return 2;                   /* voltage first, still off */
        return MOT_READ(MOT_CTRL, &v) || MOT_WRITE(MOT_CTRL, v & ~MOT_PD) ? 3 : 0;
    }
    for (i = 0; i < 5u; i++)            /* off must work */
        if (!MOT_READ(MOT_CTRL, &v) && !MOT_WRITE(MOT_CTRL, v | MOT_PD))
            return 0;
    return 3;
}
