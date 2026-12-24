/* Sleep and wake of the panel, an S6E8AA5X01 OLED (disp.c; tests/panel_test.c).
 *
 * Commands and times from Samsung's GPL source, sprd-dsi-panel-dsi_s6e8aa5x01.dtsi: off = 28, 20 ms, 10, 120 ms; on = 11, 142 ms, 29.  The
 * panel keeps its supply and its settings, and the picture goes on being sent to it, so nothing has to be set up again.  The DSI host
 * (1.21a) sends a command in low power mode between two pictures, set up as Linux' dw-mipi-dsi.c does for this host.  If the panel should
 * not take commands sent so, it does not take the one to sleep either.
 * Called with every 60 Hz tick; it never waits.  The provider defines dsi_rd(offset) and dsi_wr(offset, value). */
#define DSI_VERSION    0x00u
#define DSI_LP_TIM     0x18u            /* room for commands: outside of the picture << 16 | in it, bytes */
#define DSI_MODE       0x34u            /* bit 0: 0 = video */
#define DSI_VID_MODE   0x38u            /* bit 15: commands in low power mode */
#define DSI_CMD_MODE   0x68u            /* bit 16: short DCS commands without parameter in low power mode */
#define DSI_GEN_HDR    0x6cu
#define DSI_CMD_STATUS 0x74u            /* bit 0: nothing waits, bit 1: no room */
#define PANEL_MS(n)    ((n) * 33u)      /* 1/32768 s */
#define PANEL_DARK     PANEL_MS(1000u)  /* black for so long first: iOS shows an empty frame now and then */
enum { PANEL_ON, PANEL_OFF, PANEL_ASLEEP, PANEL_WAKING };
static struct panel { uint32_t state, hold, due, ms, again, dark, since, waits, tries, fails, broken, sleeps, checked; } panel;

static int panel_send(uint32_t cmd, uint32_t now, uint32_t ms, uint32_t state)
{
    if (dsi_rd(DSI_CMD_STATUS) & 2u)
        return 0;                       /* again with the next tick */
    if ((dsi_rd(DSI_LP_TIM) & 0xff0000u) < 16u << 16)
        dsi_wr(DSI_LP_TIM, 16u << 16 | 4u);
    dsi_wr(DSI_VID_MODE, dsi_rd(DSI_VID_MODE) | 1u << 15);
    dsi_wr(DSI_CMD_MODE, dsi_rd(DSI_CMD_MODE) | 1u << 16);
    dsi_wr(DSI_GEN_HDR, 0x05u | cmd << 8);
    panel.waits = 1;
    panel.tries = 0;
    panel.hold = 1;
    panel.ms = PANEL_MS(ms);
    panel.due = now + panel.ms;
    panel.state = state;
    return 1;
}

static void panel_tick(uint32_t want_on, uint32_t now)
{
    if (panel.waits) {                  /* has the last command gone out? */
        if (dsi_rd(DSI_CMD_STATUS) & 1u) {
            panel.waits = 0;
            panel.due = now + panel.ms; /* the panel's time runs from here */
        }
        else if (++panel.tries < 30u)
            return;
        else {                          /* half a second: never put it to sleep again, but still try to wake it */
            panel.waits = 0;
            panel.fails++;
            panel.broken = 1;
            panel.again = 3;
        }
    }
    if (panel.hold) {                   /* the clock goes round every 36 hours: compare only until the time is over, once */
        if ((int32_t)(now - panel.due) < 0)
            return;
        panel.hold = 0;
    }
    switch (panel.state) {
    case PANEL_ON:
        if (want_on) {
            panel.dark = 0;
            if (panel.again && panel_send(0x29u, now, 500u, PANEL_ON))
                panel.again--;          /* after a failure: the one before may have come too early for the panel */
            return;
        }
        if (!panel.dark) {
            panel.dark = 1;
            panel.since = now;
        }
        if (panel.broken || now - panel.since < PANEL_DARK)
            return;
        if (!panel.checked) {           /* the host that is expected, sending video? */
            panel.checked = 1;
            if (dsi_rd(DSI_VERSION) >> 16 != 0x3132u || dsi_rd(DSI_MODE) & 1u) {
                panel.broken = 1;
                return;
            }
        }
        (void)panel_send(0x28u, now, 20u, PANEL_OFF);
        return;
    case PANEL_OFF:
        if (want_on) {
            if (panel_send(0x29u, now, 20u, PANEL_ON))
                panel.dark = 0;
        } else if (!panel.broken && panel_send(0x10u, now, 120u, PANEL_ASLEEP))
            panel.sleeps++;
        return;
    case PANEL_ASLEEP:
        if (want_on)
            (void)panel_send(0x11u, now, 142u, PANEL_WAKING);
        return;
    default:                            /* waking: lit even if it is to go off again, then it starts from the top */
        if (panel_send(0x29u, now, 20u, PANEL_ON))
            panel.dark = 0;
    }
}
