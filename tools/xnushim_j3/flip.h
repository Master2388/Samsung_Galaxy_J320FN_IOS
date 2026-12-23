/* Which picture the panel shows, and when iOS may go on (disp.c; tests/flip_test.c).
 *
 * iOS has three picture buffers.  Until Run 170 a picture counted as done when the panel had taken it over, so iOS waited
 * about 11 ms for each one.  Now it counts as done once it is drawn and handed to the panel: the panel still reads the
 * picture before it, and iOS draws the next one in the third buffer.  That next one is only handed over when the panel has
 * taken the one before; so iOS never gets back a buffer that is still being read.
 * Run 185's log: often iOS uses only two of them in turn, and starts to draw in the one that the panel still reads.  So the
 * chip asks flip_use() before it draws for the screen, and waits (Run 186). */
#define FLIP_LEN 0x384000u              /* one picture */
static uint32_t before;                 /* what the panel showed before `shown` */

/* 0 = not on the panel, 1 = the panel still reads it until the next frame, 2 = it is the picture shown now */
static uint32_t flip_use(uint32_t pa)
{
    if (latch_wait && pa - before < FLIP_LEN && *(volatile uint32_t *)(dispc + SHDW_OSD_BASE) != shown)
        return 1u;
    return pa - shown < FLIP_LEN ? 2u : 0u;
}

static void show_at(uint32_t pa)
{
    if (pa == shown || !dispc)
        return;
#ifdef __arm__
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    *(volatile uint32_t *)(dispc + OSD_BASE) = pa;
#ifdef __arm__
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    *(volatile uint32_t *)(dispc + DPI_CTRL) |= 1u << 5;
    before = shown;
    shown = pa;
    latch_wait = 1u;
    latch_t0 = pace_now();
    j3_flips[0]++;
    latch_again();
}

/* has the panel taken over the last picture handed to it? */
static int latched(void)
{
    if (latch_wait) {
        if (*(volatile uint32_t *)(dispc + SHDW_OSD_BASE) != shown) {
            if (pace_now() - latch_t0 < 32768u * 66u / 1000u)
                return 0;
            j3_flips[2]++;
        }
        latch_wait = 0;
    }
    return 1;
}

/* the chip has finished the picture asked for: 1 = handed to the panel */
static int flip_drawn(void)
{
    if (!next_pa || !j3_mali_done(next_seq) || !latched())
        return 0;
    pace_drawn = pace_now();
    show_at(next_pa);
    next_pa = 0;
    return 1;
}

/* 1 = the picture asked for has been handed to the panel, so iOS may go on */
static int flip_check(void)
{
    if (!latched())
        return !next_pa;
    if (next_pa) {
        if (!j3_mali_done(next_seq) && ++next_wait < 30u)
            return 0;                   /* still being drawn */
        if (next_wait >= 30u)
            j3_flips[1]++;
        pace_drawn = pace_now();
        show_at(next_pa);
        next_pa = 0;
    }
    return 1;
}
