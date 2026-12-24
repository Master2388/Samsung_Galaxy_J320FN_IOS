/* Sleep, wake and brightness of the panel, an S6E8AA5X01 OLED (disp.c; tests/panel_test.c).
 *
 * Commands and times from Samsung's GPL source, sprd-dsi-panel-dsi_s6e8aa5x01.dtsi: off = 28, 20 ms, 10, 120 ms; on = 11, 142 ms, 29.  The
 * panel keeps its supply and its settings, and the picture goes on being sent to it, so nothing has to be set up again.  The DSI host
 * (1.21a) sends a command in low power mode between two pictures, set up as Linux' dw-mipi-dsi.c does for this host.  If the panel should
 * not take commands sent so, it does not take the one to sleep either.
 * Brightness (Run 219): the panel lights each line for only a part of the time; the number of dark lines goes from 0x00f (Samsung's
 * brightest step) to 0x4ee (its darkest), of about 0x500.  Unlock (f0 5a 5a), set (b2), take over (f7 03), lock (f0 a5 a5).  Samsung also
 * changes the colour curve and a supply voltage with each step, from values in the panel; that is not done here.
 * Called with every 60 Hz tick; it never waits.  The provider defines dsi_rd(offset) and dsi_wr(offset, value). */
#define DSI_VERSION    0x00u
#define DSI_LP_TIM     0x18u            /* room for commands: outside of the picture << 16 | in it, bytes */
#define DSI_MODE       0x34u            /* bit 0: 0 = video */
#define DSI_VID_MODE   0x38u            /* bit 15: commands in low power mode */
#define DSI_CMD_MODE   0x68u            /* bits 16, 17, 19: DCS commands without, with one, with more parameters in low power mode */
#define DSI_GEN_HDR    0x6cu
#define DSI_GEN_DATA   0x70u
#define DSI_CMD_STATUS 0x74u            /* bit 0: nothing waits, bit 1: no room; bits 2, 3: same for the data */
#define PANEL_MS(n)    ((n) * 33u)      /* 1/32768 s */
#define PANEL_DARK     PANEL_MS(1000u)  /* black for so long first: iOS shows an empty frame now and then */
enum { PANEL_ON, PANEL_OFF, PANEL_ASLEEP, PANEL_WAKING };
static struct panel { uint32_t state, hold, due, ms, again, dark, since, waits, tries, fails, broken, sleeps, checked, step, level, sent, sets; } panel;

static void panel_low_power(void)
{
    if ((dsi_rd(DSI_LP_TIM) & 0xff0000u) < 16u << 16)
        dsi_wr(DSI_LP_TIM, 16u << 16 | 4u);
    dsi_wr(DSI_VID_MODE, dsi_rd(DSI_VID_MODE) | 1u << 15);
    dsi_wr(DSI_CMD_MODE, dsi_rd(DSI_CMD_MODE) | 0xbu << 16);
}

/* the host that is expected, sending video? */
static int panel_host(void)
{
    if (!panel.checked) {
        panel.checked = 1;
        if (dsi_rd(DSI_VERSION) >> 16 != 0x3132u || dsi_rd(DSI_MODE) & 1u)
            panel.broken = 1;
    }
    return !panel.broken;
}

/* level 1 to 1025, from iOS's slider; the eye sees equal steps when the light goes with the square */
static uint32_t panel_dark_lines(uint32_t level)
{
    uint32_t v = level > 1025u ? 1024u : level - 1u;
    return 0x4eeu - (0x4eeu - 0x00fu) * (v * v >> 10) / 1024u;
}

/* the four commands of one brightness step, as far as there is room */
static void panel_bright(void)
{
    uint32_t n = panel_dark_lines(panel.level);
    for (; panel.step <= 4u; panel.step++, panel.tries = 0) {
        if (dsi_rd(DSI_CMD_STATUS) & 0xau) {
            if (++panel.tries < 30u)
                return;
            break;                      /* the wait for "nothing waits" then finds the fault */
        }
        if (panel.step == 3u) {
            dsi_wr(DSI_GEN_HDR, 0x15u | 0xf7u << 8 | 0x03u << 16);
        } else if (panel.step == 2u) {
            dsi_wr(DSI_GEN_DATA, 0xb2u | (n >> 8) << 8 | (n & 0xffu) << 16 | 0x28u << 24);
            dsi_wr(DSI_GEN_DATA, 0x0a00u);
            dsi_wr(DSI_GEN_HDR, 0x39u | 6u << 8);
        } else {
            dsi_wr(DSI_GEN_DATA, panel.step == 1u ? 0x5a5af0u : 0xa5a5f0u);
            dsi_wr(DSI_GEN_HDR, 0x39u | 3u << 8);
        }
    }
    panel.step = 0;
    panel.waits = 1;
    panel.tries = 0;
    panel.ms = 0;
    panel.sent = panel.level;
    panel.sets++;
}

static int panel_send(uint32_t cmd, uint32_t now, uint32_t ms, uint32_t state)
{
    if (dsi_rd(DSI_CMD_STATUS) & 2u)
        return 0;                       /* again with the next tick */
    panel_low_power();
    dsi_wr(DSI_GEN_HDR, 0x05u | cmd << 8);
    panel.waits = 1;
    panel.tries = 0;
    panel.hold = 1;
    panel.ms = PANEL_MS(ms);
    panel.due = now + panel.ms;
    panel.state = state;
    return 1;
}

static void panel_tick(uint32_t want_on, uint32_t level, uint32_t now)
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
        if (panel.step) {               /* always all four, also when it is to go off */
            panel_bright();
            return;
        }
        if (want_on) {
            panel.dark = 0;
            if (panel.again && panel_send(0x29u, now, 500u, PANEL_ON))
                panel.again--;          /* after a failure: the one before may have come too early for the panel */
            else if (!panel.again && level && level != panel.sent && panel_host() && (dsi_rd(DSI_CMD_STATUS) & 5u) == 5u) {
                panel_low_power();
                panel.level = level;
                panel.step = 1;
                panel.tries = 0;
                panel_bright();
            }
            return;
        }
        if (!panel.dark) {
            panel.dark = 1;
            panel.since = now;
        }
        if (now - panel.since < PANEL_DARK || !panel_host())
            return;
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
            if (panel_send(0x11u, now, 142u, PANEL_WAKING))
                panel.sent = 0;
        return;
    default:                            /* waking: lit even if it is to go off again, then it starts from the top */
        /* The panel forgets its brightness while it sleeps (seen in Run 219): set it before there is light, one picture for it to take over */
        if (!panel.step && level && !panel.sent && panel_host() && (dsi_rd(DSI_CMD_STATUS) & 5u) == 5u) {
            panel_low_power();
            panel.level = level;
            panel.step = 1;
            panel.tries = 0;
        }
        if (panel.step) {
            panel_bright();
            if (!panel.step) {
                panel.hold = 1;
                panel.ms = PANEL_MS(20u);
                panel.due = now + panel.ms;
            }
            return;
        }
        if (panel_send(0x29u, now, 20u, PANEL_ON))
            panel.dark = 0;
    }
}
