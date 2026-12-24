/* Setting a core's timer (shim_hw.c; tests/decr_test.c).  Interrupts are masked here.
 *
 * Run 225: the kernel's idle routine also sets the timer anew right after its wait, before it allows interrupts again.  When the timer
 * itself had ended the wait, clearing it here threw that wake-up away: the kernel found the time already passed, asked for its smallest
 * value (10 ticks: nothing on an iPhone, 0.3 ms at 32 kHz), waited again, masked, and so on, about 1,200 times a second, until some
 * other interrupt came (Run 224).  So if the timer's interrupt is still waiting, it is kept waiting: the handler then runs as soon as
 * interrupts are allowed, and the kernel looks which of its timers are due.
 * The provider defines rd, wr, decr_sync, gicd and the TMR_ and GICD_ names. */
uint32_t decr_kept[2];                  /* how often, for the log */
static void decr_set(uintptr_t t, uint32_t core, uint32_t bit, uint32_t v)   /* bit: its interrupt, 60 or 61, in the second word */
{
    uint32_t due;
    /* As Samsung does: wait until the last load has reached the 32 kHz side (bit 4 = busy).  A load during
     * that time may be lost, and with it the wake-up.  Until Run 161 core 0 did not wait, and the 250 ms
     * check in emmc.c hid it: a 1 ms sleep of the graphics driver took about 150 ms. */
    for (uint32_t i = 0; i < 2000u && (rd(t + TMR_INT(0)) & 0x10u); i++)
        ;
    wr(t + TMR_CTL(0), 0);              /* stopped: it cannot go off between the look and the clearing */
    decr_sync();
    due = rd(gicd + GICD_ISPENDR + 4u) & bit;
    wr(t + TMR_INT(0), rd(t + TMR_INT(0)) | 0x8u);
    wr(t + TMR_LOAD(0), v);
    wr(t + TMR_INT(0), 0x1u);
    wr(t + TMR_CTL(0), 0x80u);          /* enable, one-shot */
    if (due) {
        decr_sync();
        wr(gicd + GICD_ISPENDR + 4u, bit);    /* stays until the handler takes it */
        decr_kept[core & 1u]++;
    }
}
