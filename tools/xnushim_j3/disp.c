/*
 * Minimal SC9830 DISPC0 OSD backend for IOMobileFramebuffer.
 *
 * Reuses the stock iOS 9.3.5 n94 IOMobileFramebuffer / AppleMobileCLCD
 * classes, but replaces AppleCLCD's hardware-touching vtable slots with
 * the small set of hooks below.  The bootloader already configured
 * DISPC0 OSD layer 0 to scan out 720x1280x32 from 0x9eb74000; we simply
 * copy each IOSurface swap into that same buffer, so the panel updates as
 * soon as DISPC0 scans the new pixels.  Pictures drawn by the graphics chip (J3_GL=2) are not copied:
 * DISPC0 is pointed at them.
 *
 * VSYNC completion / VBL delivery uses an XNU thread_call timer scheduled
 * at 60 Hz (timebase on this port is 32.768 kHz: 546 ticks/frame).
 */
#include <stdint.h>

#define PHYS_TO_KV_OFF   0u          /* SC9830 XNU identity map (phys == virt) */
#define XNU_RAM_END_PA   0x9eb00000u /* largest MEMSIZE in mkxnu_j3.py; a sanity check only */
#define DISP_FB_PA       0x9eb74000u /* loader / DISPC0 OSD base buffer */
#define DISP_W           720u
#define DISP_H           1280u
#define DISP_STRIDE      (DISP_W * 4u)
#define FOURCC_BGRA      0x42475241u
#define FRAME_TICKS      546ull      /* 32768 / 60 */
#define FRAME_NS         16666667u

/* XNU helpers (same n94 13G36 kernelcache addresses used by m0xnu). */
typedef void *(*tc_alloc_t)(void (*)(void *, void *), void *);
#define tc_alloc ((tc_alloc_t)0x800456e9)
typedef int (*tc_enter_delayed_int_t)(void *, uint32_t, uint32_t, uint32_t,
                                      uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
#define tc_enter_delayed_int ((tc_enter_delayed_int_t)0x800465e9)
#define tc_enter_delayed(tc, dl) \
    tc_enter_delayed_int((tc), 0u, 0u, 0u, (uint32_t)(dl), (uint32_t)((dl) >> 32), 0u, 0u, 1u)
#define clk_int_deadline ((void (*)(uint32_t, uint32_t, uint64_t *))0x8001edbd)

typedef void (*iomfb_swap_complete_t)(void *self, int completed);
#define iomfb_swap_complete ((iomfb_swap_complete_t)0x80d39a55)
typedef void (*iomfb_vbl_notify_t)(void *self, uint32_t period_ns);
#define iomfb_vbl_notify ((iomfb_vbl_notify_t)0x80d3a375)
typedef int (*iomfb_start_t)(void *self, void *provider);
#define iomfb_start ((iomfb_start_t)0x80d360b9)
typedef void (*iomfb_vbl_clients_t)(void *self, uint32_t, uint32_t, uint32_t,
                                    uint32_t, uint32_t, uint32_t);
#define iomfb_vbl_clients ((iomfb_vbl_clients_t)0x80d376ed)

extern void exy_putc(char c);
extern volatile uint32_t exy_dbg_watch;
extern volatile uint32_t exy_display_active;

static void *vsync_tc;
static uint64_t vsync_next_dl;
extern volatile uint32_t j3_gpu_line;  /* gpu.c */
volatile uint32_t disp_swaps;         /* also read by emmc.c, exy_debug_poll */

extern void (*volatile exy_fb_putc)(char);
static void fb_quiet(char c)
{
    (void)c;
}

static void dputs(const char *s)
{
    while (*s)
        exy_putc(*s++);
}

static void dputdec(uint32_t v)
{
    char b[12];
    int i = 0;
    if (!v) {
        exy_putc('0');
        return;
    }
    while (v) {
        b[i++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (i--)
        exy_putc(b[i]);
}

static void copy_row(uint8_t *dst, const uint8_t *src, uint32_t nbytes)
{
    uint32_t n = nbytes >> 2;
    uint32_t *d = (uint32_t *)(void *)dst;
    const uint32_t *s = (const uint32_t *)(const void *)src;
    while (n >= 8u) {
        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
        d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7];
        d += 8; s += 8; n -= 8u;
    }
    while (n--)
        *d++ = *s++;
}

/* Extract physical memory segments from an IOMobileFramebuffer IOSurface
 * and copy them into the fixed DISPC0 OSD framebuffer at 0x9eb74000. */
static uint32_t blit_surface(void *surf)
{
    typedef void *(*get_md_t)(void *surf, uint32_t plane);
    typedef uint32_t (*get_off_t)(void *surf, uint32_t plane);
    typedef uint32_t (*get_phys_t)(void *md, uint32_t off, uint32_t *len);

    if (!surf)
        return 0;
    void **svt = *(void ***)surf;
    if (!svt)
        return 0;
    void *md = ((get_md_t)svt[0x64 / 4])(surf, 0);
    if (!md)
        return 0;
    uint32_t base_off = ((get_off_t)svt[0x6c / 4])(surf, 0);
    uint32_t src_stride = *(const uint32_t *)((const uint8_t *)surf + 0x68);
    if (src_stride < DISP_STRIDE || src_stride > DISP_STRIDE * 4u ||
        (src_stride & 3u) != 0u)
        src_stride = DISP_STRIDE;

    void **mvt = *(void ***)md;
    if (!mvt)
        return 0;
    get_phys_t get_phys = (get_phys_t)mvt[0x84 / 4];
    if (!get_phys)
        return 0;

    uint8_t *dst = (uint8_t *)(uintptr_t)DISP_FB_PA;
    uint32_t total_src = DISP_H * src_stride;
    uint32_t seg_off = 0, seg_pa = 0, seg_end = 0;
    uint32_t rows_done = 0;

    /* While the graphics test shows its progress, leave the bottom of the screen alone. */
    uint32_t rows = j3_gpu_line ? j3_gpu_line : DISP_H;
    for (uint32_t y = 0; y < rows; y++) {
        uint32_t row_off = y * src_stride;
        uint32_t row_dst = y * DISP_STRIDE;
        uint32_t x = 0;
        while (x < DISP_STRIDE) {
            uint32_t cur = row_off + x;
            if (cur >= seg_end) {
                uint32_t sl = 0;
                uint32_t p = get_phys(md, base_off + cur, &sl);
                if (!p || !sl || (p & 3u) || p < 0x80000000u ||
                    p >= XNU_RAM_END_PA)
                    goto done;
                uint32_t rem = total_src - cur;
                if (sl > rem)
                    sl = rem;
                if (sl > XNU_RAM_END_PA - p)
                    sl = XNU_RAM_END_PA - p;
                seg_off = cur;
                seg_pa = p;
                seg_end = cur + sl;
            }
            uint32_t chunk = DISP_STRIDE - x;
            uint32_t avail = seg_end - cur;
            if (avail < chunk)
                chunk = avail;
            uintptr_t src_va = (uintptr_t)(seg_pa + (cur - seg_off) +
                                           PHYS_TO_KV_OFF);
            copy_row(dst + row_dst + x, (const uint8_t *)src_va, chunk);
            x += chunk;
        }
        rows_done++;
    }
done:
    __asm__ volatile("dsb sy" ::: "memory");
    return rows_done;
}

/* Screen off.  iOS first shows an empty frame, then asks the display to power down.  The panel is an
 * OLED, so black pixels give no light; after a second of black the panel is also sent to sleep (panel.h).  iOS's
 * power request does not come on this port (0 in every log), so nothing may wait for it.
 * The next real frame lights the screen again, whatever the power request says, so a missed request cannot leave it dark.
 * In the commpage below the battery data, for j3touchd and j3probe. */
#define DISP_SHARE_OFF 0xd40u
struct disp_share { uint32_t magic, dark, offs, ons, power_req, empty; };
#define commpage_ptr (*(uint8_t *volatile *)0x80457114)
static struct disp_share ds;
volatile uint32_t j3_dark;               /* screen off: nobody else may draw either */
#define DSI_PA         0x21800000u
static uintptr_t dsi;
static uint32_t dsi_rd(uint32_t o) { return *(volatile uint32_t *)(dsi + o); }
static void dsi_wr(uint32_t o, uint32_t v)
{
    *(volatile uint32_t *)(dsi + o) = v;
    __asm__ volatile("dsb sy" ::: "memory");
}
#include "panel.h"
static volatile uint32_t bright;        /* 0 = iOS has not said yet, else 1 to 1025 */
void j3_bright_set(uint32_t level) { bright = 1u + (level > 1024u ? 1024u : level); }     /* mali.c, for backboardd */

static void disp_publish(void)
{
    static struct disp_share *out;
    if (!out && commpage_ptr) {
        struct disp_share *o = (struct disp_share *)(commpage_ptr + DISP_SHARE_OFF);
        if (o->magic || o->dark || o->offs)
            return;                     /* in use after all */
        out = o;
    }
    if (out) {
        struct disp_share d = ds;
        /* upper halves (Run 217): times asleep; panel state | failed commands << 4 | not used any more << 7 | DSI: video mode bits 0, 1, 15 << 8 |
         * low power bit for commands << 11 | its status bits 0 to 3 << 12 */
        d.magic = 0x4a334453u;          /* J3DS */
        /* requests: those of iOS (0 in every log), brightness << 8, times it was set << 20 (Run 219) */
        d.power_req = (ds.power_req & 0xffu) | panel.sent << 8 | panel.sets << 20;
        d.offs = (ds.offs & 0xffffu) | panel.sleeps << 16;
        d.empty = (ds.empty & 0xffffu) | (panel.state | (panel.fails > 7u ? 7u : panel.fails) << 4 | panel.broken << 7) << 16;
        if (panel.checked) {
            uint32_t v = dsi_rd(DSI_VID_MODE);
            d.empty |= ((v & 3u) | (v >> 13 & 4u) | (dsi_rd(DSI_CMD_MODE) >> 13 & 8u) | (dsi_rd(DSI_CMD_STATUS) & 15u) << 4) << 24;
        }
        *out = d;
    }
}

/* Which memory the panel shows.  As sprdfb_dispc.c: write the address, then the update bit; the shadow register
 * changes at the next frame.  The previous picture is given back to iOS only then. */
#define DISPC_PA       0x20800000u
#define OSD_BASE       0x44u
#define DPI_CTRL       0x80u
#define SHDW_OSD_BASE  0x104u
extern uint32_t j3_scan_lookup(uint32_t surf);
extern uint32_t j3_mali_queued(void);
extern int j3_mali_done(uint32_t seq);
#define disp_io_map ((uintptr_t (*)(uintptr_t, uint32_t))0x800c0bf5)
static uintptr_t dispc;
static uint32_t shown = DISP_FB_PA, next_pa, next_seq, next_wait, latch_wait, latch_t0;
/* After a flip: look every 2 ms whether the panel has taken it over, not only at the 60 Hz tick (Run 164: 21 to 30 ms
 * per picture were lost there). */
static void *latch_tc;
extern uintptr_t gpt0;
static uint32_t pace_now(void) { return ~*(volatile uint32_t *)(gpt0 + 0x30u); }
/* how much later than asked these looks come, by the core they run on: ticks, count for core 0, then core 1 */
static volatile uint32_t late_look[4];
static uint32_t latch_armed;
static void late_note(void)
{
    uint32_t c, d = pace_now() - latch_armed;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(c));
    c = (c & 1u) * 2u;
    late_look[c] += d > 66u ? d - 66u : 0u;     /* 2 ms = 65.5 ticks */
    late_look[c + 1u]++;
}
static void latch_look(uint32_t ms)
{
    uint64_t dl = 0;
    if (!latch_tc)
        return;
    latch_armed = pace_now() - (2u - ms) * 33u;
    clk_int_deadline(ms, 1000000, &dl);
    tc_enter_delayed(latch_tc, dl);
}
static void latch_again(void) { latch_look(2); }
volatile uint32_t j3_flips[4];          /* flips, not ready in time, not latched in time, copies */

static uint32_t pace_ask, pace_drawn, pace_done;
#include "flip.h"

uint32_t j3_flip_use(uint32_t pa) { return dispc ? flip_use(pa) : 0; }
volatile uint32_t j3_front[3];          /* mali.c: jobs that waited for the panel, longest wait (ticks), jobs into the picture shown */

/* The worker of mali.c shows a picture the moment it is finished, the 60 Hz tick does the rest: one at a time. */
static uint32_t flip_busy;
static int flip_lock(uint32_t tries)
{
    while (__atomic_exchange_n(&flip_busy, 1u, __ATOMIC_ACQUIRE))
        if (!--tries)
            return 0;
    return 1;
}
static void flip_unlock(void) { __atomic_store_n(&flip_busy, 0u, __ATOMIC_RELEASE); }

/* Where the time of a picture goes, only while pictures follow each other within 150 ms.  1/32768 s:
 * [0] pictures, [1] asked for until drawn, [2] drawn until on the panel, [3] waiting for iOS to ask for the next one */
volatile uint32_t j3_pace[4];

void j3_flip_drawn(void)
{
    int shown_now;
    if (!next_pa || !j3_mali_done(next_seq) || !flip_lock(1u))
        return;                         /* if the lock is taken, the tick is looking at it right now */
    shown_now = !ds.dark && flip_drawn();
    flip_unlock();
    if (shown_now)
        latch_look(0);                  /* tell iOS at once: it can start on the next picture */
}

static int flip_poll(void)
{
    int r;
    if (!flip_lock(1u))
        return 0;
    r = flip_check();
    flip_unlock();
    return r;
}

static void pace_complete(void)
{
    uint32_t now = pace_now(), all = now - pace_done;
    if (pace_ask && all < 32768u * 150u / 1000u && pace_ask - pace_done < all) {
        j3_pace[0]++;
        j3_pace[1] += (int32_t)(pace_drawn - pace_ask) > 0 ? pace_drawn - pace_ask : 0;
        j3_pace[2] += (int32_t)(pace_drawn - pace_ask) > 0 ? now - pace_drawn : now - pace_ask;
        j3_pace[3] += pace_ask - pace_done;
    }
    pace_done = now;
    pace_ask = 0;
}

static uint32_t surface_page(void *surf)
{
    typedef void *(*get_md_t)(void *surf, uint32_t plane);
    typedef uint32_t (*get_off_t)(void *surf, uint32_t plane);
    typedef uint32_t (*get_phys_t)(void *md, uint32_t off, uint32_t *len);
    void **svt = surf ? *(void ***)surf : 0, **mvt, *md;
    uint32_t len = 0;
    md = svt ? ((get_md_t)svt[0x64 / 4])(surf, 0) : 0;
    mvt = md ? *(void ***)md : 0;
    if (!mvt || !mvt[0x84 / 4])
        return 0;
    return ((get_phys_t)mvt[0x84 / 4])(md, ((get_off_t)svt[0x6c / 4])(surf, 0), &len) & ~0xfffu;
}

static void go_dark(void)
{
    volatile uint32_t *fb = (volatile uint32_t *)(uintptr_t)DISP_FB_PA;
    uint32_t n = DISP_H * DISP_W, i;    /* also the graphics test's part */
    if (!ds.dark) {
        j3_dark = 1;
        for (i = 0; i < n; i++)
            fb[i] = 0;
        __asm__ volatile("dsb sy" ::: "memory");
        i = (uint32_t)flip_lock(100000u);
        next_pa = 0;
        show_at(DISP_FB_PA);
        if (i)
            flip_unlock();
        ds.dark = 1;
        ds.offs++;
    }
    disp_publish();
}

/* IOMobileFramebuffer slot 277, called after a change: +0x9b8 is what IOKit wants, +0x9bc what the
 * window server wants.  Apple's driver powers down when either is 0. */
void exy_clcd_power(uint8_t *self)
{
    uint32_t on = *(uint32_t *)(self + 0x9b8u) && *(uint32_t *)(self + 0x9bcu);
    ds.power_req = ds.power_req << 1 | on;
    if (on)
        disp_publish();
    else
        go_dark();
}

void exy_clcd_swap_begin(uint8_t *self);

/* between two ticks: is the picture on the panel?  Then tell iOS, and start the next one if it is waiting */
static int latch_gated_action(void *owner, void *a0, void *a1, void *a2, void *a3)
{
    uint8_t *s = (uint8_t *)owner;
    (void)a0; (void)a1; (void)a2; (void)a3;
    if (!flip_poll()) {
        if (latch_wait)
            latch_again();
        return 0;
    }
    if (*(void **)(s + 0x918)) {
        pace_complete();
        iomfb_swap_complete(owner, 1);
    }
    if (!*(void **)(s + 0x918) && *(void **)(s + 0x91c))
        exy_clcd_swap_begin(s);
    return 0;
}

static int vbl_gated_action(void *owner, void *a0, void *a1, void *a2, void *a3)
{
    (void)a0; (void)a1; (void)a2; (void)a3;
    uint8_t *s = (uint8_t *)owner;
    if (flip_poll() && *(void **)(s + 0x918)) {
        pace_complete();
        iomfb_swap_complete(owner, 1);
    }
    iomfb_vbl_notify(owner, FRAME_NS);
    if (*(uint32_t *)(s + 0x92c))
        iomfb_vbl_clients(owner, *(uint32_t *)(s + 0x58),
                          *(uint32_t *)(s + 0x5c), *(uint32_t *)(s + 0x60),
                          *(uint32_t *)(s + 0x64), *(uint32_t *)(s + 0x68),
                          *(uint32_t *)(s + 0x6c));
    if (!*(void **)(s + 0x918) && *(void **)(s + 0x91c))
        exy_clcd_swap_begin(s);
    return 0;
}

extern void j3_smp_publish(void);
extern void j3_mali_dark(void);
extern void j3_rest_care(uint32_t dark, uint32_t now);
extern volatile uint32_t exy_rest;          /* smp.c: idle cores may rest */

/* 60 times a second, only from the tick below */
static void panel_care(void)
{
    static uint32_t busy, told, told_sets;
    uint32_t now;
    if (!dsi || __atomic_exchange_n(&busy, 1u, __ATOMIC_ACQUIRE))
        return;
    panel_tick(!ds.dark, bright, pace_now());
    if (ds.dark)
        j3_mali_dark();
    j3_rest_care(ds.dark, pace_now());
    now = panel.state | panel.sleeps << 4 | panel.fails << 24 | panel.broken << 31;
    if (now != told || panel.sets != told_sets) {
        told = now;
        told_sets = panel.sets;
        disp_publish();
    }
    __atomic_store_n(&busy, 0u, __ATOMIC_RELEASE);
}

/* For j3probe's log: lost timer wake-ups (emmc.c), picture flips, pictures tied by the graphics service, chip counters. */
#define PERF_SHARE_OFF 0xd80u
extern volatile uint32_t j3_tq[5];
extern volatile uint32_t j3_scan_binds, j3_mali_stat[8], j3_mali_perf[10], j3_mali_cycles[2];
static void perf_publish(void)
{
    volatile uint32_t *w = (volatile uint32_t *)commpage_ptr;
    static uint32_t ok;
    uint32_t i;
    if (!w)
        return;
    w += PERF_SHARE_OFF / 4u;
    if (!ok) {
        for (i = 0; i < 32u; i++)
            if (w[i])
                return;                 /* in use after all */
        ok = 1;
    }
    for (i = 0; i < 4u; i++) {
        w[1u + i] = i < 2u ? (j3_tq[2u * i] & 0xffffu) | j3_tq[2u * i + 1u] << 16 : late_look[i];
        w[5u + i] = j3_flips[i];
    }
    w[6] = (j3_flips[1] & 0xfffu) | j3_front[2] << 12;
    w[7] = (j3_flips[2] & 0xfffu) | j3_front[0] << 12;
    w[8] = (j3_flips[3] & 0xffffu) | j3_front[1] << 16;
    w[9] = j3_scan_binds;
    w[10] = disp_swaps;
    for (i = 0; i < 8u; i++)
        w[11u + i] = j3_mali_stat[i];
    for (i = 0; i < 10u; i++)
        w[19u + i] = i < 4u ? j3_pace[i] : j3_mali_perf[i];
    w[29] = j3_tq[4];
    w[30] = late_look[0];
    w[31] = late_look[1];
    w[0] = 0x4a335046u;                 /* J3PF */
}

static void exy_latch_tick(void *p0, void *p1)
{
    typedef int (*run_action_t)(void *g, int (*fn)(void *, void *, void *, void *, void *), void *, void *, void *, void *);
    void *gate = p0 ? *(void **)((uint8_t *)p0 + 0x970) : 0;
    void **gvt = gate ? *(void ***)gate : 0;
    (void)p1;
    late_note();
    if (gvt)
        ((run_action_t)gvt[0x70 / 4])(gate, latch_gated_action, 0, 0, 0, 0);
}

static void exy_vsync_tick(void *p0, void *p1)
{
    (void)p1;
    uint8_t *self = (uint8_t *)p0;
    uint64_t now = 0;
    clk_int_deadline(0, 1000, &now);
    vsync_next_dl = now + FRAME_TICKS;
    if (vsync_tc)
        tc_enter_delayed(vsync_tc, vsync_next_dl);
    j3_smp_publish();
    perf_publish();
    panel_care();
    if (!self)
        return;
    void *gate = *(void **)(self + 0x970);
    if (gate) {
        typedef int (*run_action_t)(void *g,
                                    int (*fn)(void *, void *, void *, void *, void *),
                                    void *, void *, void *, void *);
        void **gvt = *(void ***)gate;
        if (gvt)
            ((run_action_t)gvt[0x70 / 4])(gate, vbl_gated_action, 0, 0, 0, 0);
    } else {
        vbl_gated_action(self, 0, 0, 0, 0);
    }
}

extern void j3_touch_start(void);
extern void j3_gpu_start(void);
extern void j3_wifi_start(void);

void *volatile j3_display_service;    /* for battery.c */
int exy_clcd_start(void *self, void *provider)
{
    int r = iomfb_start(self, provider);
    if (r)
        j3_display_service = self;
    if (r && !vsync_tc) {
        dispc = disp_io_map(DISPC_PA, 0x1000u);
        dsi = disp_io_map(DSI_PA, 0x1000u);
        latch_tc = tc_alloc(exy_latch_tick, self);
        vsync_tc = tc_alloc(exy_vsync_tick, self);
        if (vsync_tc) {
            uint64_t dl = 0;
            clk_int_deadline(100, 1000000, &dl);
            tc_enter_delayed(vsync_tc, dl);
        }
        j3_touch_start();
        j3_gpu_start();
        j3_wifi_start();
    }
    return r;
}

void exy_clcd_s278(uint8_t *self)
{
    /* Mirror IOMobileFramebuffer slot 278 init without the PurpleGfxMem
     * default-surface lookup that would sleep forever without Apple VRAM. */
    for (uint32_t i = 0; i < 0x220u; i += 4u)
        *(uint32_t *)(self + 0x88u + i) = 0;
    for (uint32_t i = 0; i < 0x224u; i += 4u)
        *(uint32_t *)(self + 0x6f0u + i) = 0;
    *(uint32_t *)(self + 0xa6cu) = 0;
    *(uint32_t *)(self + 0x138u) = 0;
    *(uint32_t *)(self + 0x128u) = ~0u;
    *(uint32_t *)(self + 0x12cu) = ~0u;
}

int exy_clcd_start_hardware(uint8_t *self, void *provider)
{
    (void)provider;
    *(uint32_t *)(self + 0x998u) = DISP_W;
    *(uint32_t *)(self + 0x99cu) = DISP_H;
    *(uint32_t *)(self + 0x9b8u) = 1;          /* IOKit wants it on */
    *(uint32_t *)(self + 0x9bcu) = 1;          /* current power state on */
    *(uint32_t *)(self + 0x9c0u) = 1;          /* target power state on */
    *(uint32_t *)(self + 0x9e4u) = FOURCC_BGRA;
    *(uint32_t *)(self + 0x9e8u) = 1;
    *(uint32_t *)(self + 0x9ecu) = 4;
    *(uint32_t *)(self + 0x9f4u) = DISP_STRIDE;
    *(uint32_t *)(self + 0xa04u) = DISP_STRIDE;
    *(uint8_t *)(self + 0xa18u) = 1;           /* isMainDisplay */
    *(uint8_t *)(self + 0xa1au) = 1;
    return 1;
}

int exy_clcd_verify_swap(void *self, uint8_t *req)
{
    (void)self;
    return req ? 1 : 0;
}

void exy_clcd_noop(void)
{
}

void exy_clcd_swap_begin(uint8_t *self)
{
    if (*(void **)(self + 0x918))
        return;
    uint8_t *req = *(uint8_t **)(self + 0x91c);
    if (!req)
        return;

    /* Pop req from TAILQ (tqh_first +0x91c, tqh_last +0x920, next +12, prev +16). */
    void *next = *(void **)(req + 12);
    void **prev = *(void ***)(req + 16);
    if (next)
        *(void ***)((uint8_t *)next + 16) = prev;
    else
        *(void ***)(self + 0x920) = prev;
    *prev = next;
    *(void **)(self + 0x918) = req;

    void *s0 = *(void **)(req + 20);
    void *s1 = *(void **)(req + 24);
    void *s2 = *(void **)(req + 28);
    void *surf0 = s0 ? s0 : (s1 ? s1 : s2);
    uint32_t nz = 0, pa = surf0 ? j3_scan_lookup(surface_page(surf0)) : 0;
    if (pa && dispc) {                  /* drawn by the graphics chip: shown by flip_poll when it is finished */
        pace_ask = pace_drawn = pace_now();
        next_seq = j3_mali_queued();
        next_wait = 0;
        __asm__ volatile("dmb" ::: "memory");
        next_pa = pa;                   /* last: the worker may show it from here on */
        flip_poll();                    /* normally finished already: on the panel at the next frame */
        if (latch_wait)
            latch_again();              /* the picture before is not on the panel yet: this one waits for it */
        nz = DISP_H;
    } else if (surf0) {
        nz = blit_surface(surf0);
        next_pa = 0;
        show_at(DISP_FB_PA);
        j3_flips[3]++;
    }
    if (!surf0 && disp_swaps) {
        ds.empty++;
        go_dark();
    } else if (nz && ds.dark) {
        ds.dark = j3_dark = exy_rest = 0;
        ds.ons++;
        disp_publish();
    }

    if (!disp_swaps) {
        /* Keep the FIQ sampler alive: Run 112 needs FIQ/timer state after
         * the UI starts.  exy_debug_poll suppresses the status strip while
         * exy_display_active is set, so the UI framebuffer is not overdrawn. */
        exy_display_active = 1;
        /* Run 137: the UI owns the panel from here on.  Kernel console text
         * was drawn over it, and the console clears the whole screen when it
         * wraps.  Keep logging to the RAM log only; exy_panic_entry turns the
         * on-screen console back on. */
        exy_fb_putc = (void (*)(char))((uintptr_t)fb_quiet | 1u);
    }
    disp_swaps++;
    if (disp_swaps <= 16u) {
        dputs("FDISP swap=");
        dputdec(disp_swaps);
        dputs(" rows=");
        dputdec(nz);
        dputs("\n");
    }
}
