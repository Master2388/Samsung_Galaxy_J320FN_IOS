/*
 * Vibration motor.  One buzz 10 s after iOS has drawn its first picture (Run 230, felt); in Run 231 short, a second before the
 * test beep of sound.c (heard).  Both only with TEST_AT_START.
 * iOS's own vibration comes later: Apple treats the motor as part of the sound hardware (mediaserverd).
 */
#include <stdint.h>
extern int j3_pmic_read(uint32_t off, uint32_t *out);
extern int j3_pmic_write(uint32_t off, uint32_t v);
#define MOT_READ  j3_pmic_read
#define MOT_WRITE j3_pmic_write
#include "motor.h"
#define TEST_AT_START 0

#define iosleep       ((void (*)(uint32_t))0x80328fd1)
#define thread_start  ((int (*)(void (*)(void *, int), void *, void **))0x80042c15)
extern uint32_t j3_mali_queued(void);           /* mali.c: jobs so far */
extern void j3_motor_log(uint32_t v);           /* battery.c: err in [J3D] torch, bits 8-15 motor, 16-23 sound */
extern uint32_t j3_sound_beep(void);            /* sound.c */
extern void j3_sound_stop(void);

static volatile uint32_t motor_on;

/* also before the phone restarts or switches off */
void j3_motor_stop(void)
{
    j3_sound_stop();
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
    for (i = 0; TEST_AT_START && i < 1800u && drawn < 100u; i++) {
        drawn += drawn || j3_mali_queued();
        iosleep(100);
    }
    v = drawn < 100u ? 0x40u : 0x80u | pulse(200u);     /* 0x40: iOS drew nothing, no buzz */
    j3_motor_log(v);
    if (v & 0x80u) {
        iosleep(1000);
        j3_motor_log(v | 0xff00u);              /* a crash in here would show */
        j3_motor_log(v | j3_sound_beep() << 8);
    }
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
