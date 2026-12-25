/*
 * Vibration motor.  Run 230: one buzz of half a second, 10 s after iOS has drawn its first picture, to prove the way to the motor.
 * iOS's own vibration comes later: Apple treats the motor as part of the sound hardware (mediaserverd).
 */
#include <stdint.h>
extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern int j3_pmic_write(uint32_t off, uint32_t v);
#define MOT_READ  j3_pmic_read
#define MOT_WRITE j3_pmic_write
#include "motor.h"

#define iosleep       ((void (*)(uint32_t))0x80328fd1)
#define thread_start  ((int (*)(void (*)(void *, int), void *, void **))0x80042c15)
extern uint32_t j3_mali_queued(void);           /* mali.c: jobs so far */
extern void j3_motor_log(uint32_t v);           /* battery.c: bits 8-15 of err in [J3D] torch */

static volatile uint32_t motor_on;

/* also before the phone restarts or switches off */
void j3_motor_stop(void)
{
    if (motor_on && !motor_set(0))
        motor_on = 0;
}

/* returns when the motor is off again */
static uint32_t pulse(uint32_t ms)
{
    int a, b;
    if (ms > MOT_MAX_MS)
        ms = MOT_MAX_MS;
    motor_on = 1;
    a = motor_set(1);
    if (!a)
        iosleep(ms);
    b = motor_set(0);
    motor_on = !!b;
    return (uint32_t)a | (uint32_t)b << 2;
}

static void motor_thread(void *arg, int r)
{
    uint32_t i, drawn = 0, v;
    (void)arg; (void)r;
    for (i = 0; i < 1800u && drawn < 100u; i++) {
        drawn += drawn || j3_mali_queued();
        iosleep(100);
    }
    v = drawn < 100u ? 0x40u : 0x80u | pulse(500u);     /* 0x40: iOS drew nothing, no buzz */
    j3_motor_log(v);
    for (;;) {
        iosleep(motor_on ? 100u : 3600000u);
        j3_motor_stop();                        /* only if switching off failed */
    }
}

void j3_motor_start(void)
{
    static void *th;
    if (!th)
        (void)thread_start(motor_thread, 0, &th);
}
