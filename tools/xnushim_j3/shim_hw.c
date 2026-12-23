/*
 * SC9830 hardware layer for the iPhone4,1 iOS 9.3.5 XNU shim.
 * Compiled with all sections prefixed .drv and linked at DRV_BASE (the
 * __text of the disabled AppleVXE380 kext), exactly as m0xnu places its
 * drivers.  Nothing here calls back into the core .text region with a
 * direct BL (the two regions are ~17 MiB apart, outside Thumb BL range).
 */
#include <stdint.h>

#define GICD_PA      0x12001000u
#define GICC_PA      0x12002000u
#define GPTIMER0_PA  0x40050000u
#define WDT_AP_PA    0x40290000u
#define WDT_CA7_PA   0x40310000u
#define ADI_CTL_PA   0x40030000u
#define ADISLAVE_PA  0x40038000u
#define FB_PA        0x9eb74000u

/* Persistent RAM log at 0x9ff00000 (mapped uncached by the entry stub),
 * same 64-byte header + ring layout as j3boot (tools/j3log.py). */
#define RAMLOG_BASE     0x9ff00000u
#define RAMLOG_MAGIC    0x474c334au
#define RAMLOG_VERSION  1u
#define RAMLOG_HDR_SIZE 64u
#define RAMLOG_RING     0x00020000u  /* 128 KiB power-of-two ring */
struct j3_ramlog_hdr {
    uint32_t magic, version, ring_size, write_pos, restarts, last_exc;
    uint32_t reserved[10];
};
static volatile struct j3_ramlog_hdr *const rl_hdr =
    (volatile struct j3_ramlog_hdr *)(uintptr_t)RAMLOG_BASE;
static volatile char *const rl_ring =
    (volatile char *)(uintptr_t)(RAMLOG_BASE + RAMLOG_HDR_SIZE);
static uint32_t rl_ready;

static inline void rl_dsb(void) { __asm__ volatile("dsb" ::: "memory"); }

void j3_ramlog_putc(char c)
{
    if (!rl_ready) {
        if (rl_hdr->magic == RAMLOG_MAGIC &&
            rl_hdr->version == RAMLOG_VERSION &&
            rl_hdr->ring_size == RAMLOG_RING) {
            rl_hdr->restarts++;
        } else {
            rl_hdr->magic = 0;
            rl_hdr->version = RAMLOG_VERSION;
            rl_hdr->ring_size = RAMLOG_RING;
            rl_hdr->write_pos = 0;
            rl_hdr->restarts = 0;
            rl_hdr->last_exc = 0;
            rl_dsb();
            rl_hdr->magic = RAMLOG_MAGIC;
            rl_dsb();
        }
        rl_ready = 1;
    }
    uint32_t pos = rl_hdr->write_pos & (RAMLOG_RING - 1u);
    rl_ring[pos] = c;
    rl_hdr->write_pos++;
    if ((rl_hdr->write_pos & 255u) == 0u)
        rl_dsb();
}

/* GPTIMER0 offsets */
#define TMR_LOAD(n)   (0x20u * (n) + 0x00u)
#define TMR_CTL(n)    (0x20u * (n) + 0x08u)
#define TMR_INT(n)    (0x20u * (n) + 0x0cu)
#define TMR_CNT_RD(n) (0x20u * (n) + 0x10u)
#define TIMER_IRQ_ID  60u

/* GICv2 distributor/CPU interface offsets */
#define SYSCNT_PA     0x40230000u
#define TIMER1_IRQ_ID 61u   /* APTIMER0 timer0, SPI 29: core 1's decrementer */
#define APTIMER0_PA   0x40220000u
#define AON_APB_PA    0x402e0000u
#define AON_EB0_SET   0x1000u       /* clock gates, set alias; bit 12 = APTIMER0 */
#define AON_RTC_EB    0x0010u       /* 32 kHz clock gates; bit 5 = APTIMER0 */
#define DEBUG_IRQ_ID  63u   /* AP system timer SPI 31 (DTS <0 31 0>) */

/* Run 112 kernel/FIQ diagnostics in the unused part of the mapped 0x9ff00000
 * persistent-RAM window.  64-entry recent ring (16 s at 250 ms), metadata
 * block and a 160-slot fixed window covering 85..125 s (40 s at 250 ms). */
#define FIQ_RING_BASE      0x9ff40000u
#define FIQ_RING_META      0x9ff41000u
#define FIQ_WIN_BASE       0x9ff50000u
#define FIQ_RING_MAGIC     0x4a334652u  /* "J3FR" */
#define FIQ_RING_SLOTS     64u
#define FIQ_WIN_SLOTS      160u
#define FIQ_RING_WORDS     16u
#define FIQ_WIN_START      (85u * 32768u)
#define FIQ_WIN_END        (125u * 32768u)

#define GICD_CTLR       0x000u
#define GICD_TYPER      0x004u
#define GICD_IGROUPR    0x080u
#define GICD_ISENABLER  0x100u
#define GICD_ICENABLER  0x180u
#define GICD_ISPENDR    0x200u
#define GICD_ICPENDR    0x280u
#define GICD_IPRIORITYR 0x400u
#define GICD_ITARGETSR  0x800u
#define GICD_SGIR       0xf00u
#define GICC_CTLR       0x000u
#define GICC_PMR        0x004u
#define GICC_IAR        0x00cu
#define GICC_EOIR       0x010u

/* AIC emulation over GICv2 (AppleInterruptController vtable hooks) */
#define AIC_INFO      0x0004u
#define AIC_CONFIG    0x0010u
#define AIC_WHOAMI    0x2000u
#define AIC_IACK      0x2004u
#define AIC_IPI_SET   0x2008u
#define AIC_TARGET    0x3000u
#define AIC_SW_SET    0x4000u
#define AIC_SW_CLR    0x4080u
#define AIC_MASK_SET  0x4100u
#define AIC_MASK_CLR  0x4180u
#define AIC_HW_STATE  0x4200u
#define AIC_EXT_INTS  192u
#define AIC_IACK_HW   (1u << 16)
#define AIC_IACK_IPI  (4u << 16)
#define AIC_IACK_OTHER 1u
#define GIC_WORDS     5u
#define IPI_SGI       0u

/* watchdog */
#define WDT_LOAD_LOW   0x00u
#define WDT_LOAD_HIGH  0x04u
#define WDT_CTRL       0x08u
#define WDT_INT_RAW    0x10u
#define WDT_LOCK       0x20u
#define WDT_IRQ_LOW    0x2cu
#define WDT_IRQ_HIGH   0x30u
#define WDT_LOAD_BUSY  (1u << 4)
#define WDT_UNLOCK     0xe551u
#define WDT_MARGIN_S   3600u   /* keep bring-up alive even if feed is delayed */
#define WDT_TICKS      (WDT_MARGIN_S * 32768u)

#define CPU_DATA_FROM_THREAD 0x5acu
#define CPU_IRQ_HANDLER      0xbcu
#define CPU_DECREMENTER      0x70u

typedef uintptr_t (*ml_io_map_t)(uintptr_t pa, uint32_t size);
#define ml_io_map ((ml_io_map_t)0x800c0bf5)       /* Thumb */
#define cpu_signal_handler ((void (*)(void))0x800bd86d)

extern void exy_putc(char c);
extern int j3_find_cpu(void *iocpu);    /* smp.c */
/* The gap for this file is small.  Code first used once IOKit runs goes to the driver area, which
 * is not executable earlier in the boot. */
#define LATE __attribute__((section(".drv.text")))
extern volatile char exy_early_buf[];
extern volatile uint32_t exy_early_len;
extern void (*volatile exy_fb_putc)(char);
extern volatile uint32_t exy_fb_ready;
extern void fbcon_attach(uint32_t *va);
extern void fbcon_putc(char c);

uint32_t exy_ncpus = 1;     /* from cpus=N, set by mkxnu_j3.py */
uintptr_t apt0;             /* core 1's timer; 0 until core 1 is started */
uint32_t exy_rtc_eb_before; /* 32 kHz clock gates as the bootloader left them */
uintptr_t gicd, gicc, gpt0, syscnt, wdt_ap, wdt_ca7, adi_ctl, adi_slave, fb_va;
volatile uint32_t exy_dbg_watch;
volatile uint32_t exy_display_active;
uint8_t exy_fiq_stack[2048] __attribute__((aligned(8)));
uint64_t exy_deadline[4] __attribute__((aligned(8)));
uint32_t exy_dbg[16];
void *exy_tc_head;
extern void fb_debug_state(uint32_t *out);
extern void exy_diag_fill_drv(void);
extern volatile uint32_t exy_fiq_sample[8];
extern volatile uint32_t exy_fiq_dbg[24];
typedef void (*exy_dump_fn_t)(uint32_t *diag, const void *ring, uint32_t ring_len);
volatile exy_dump_fn_t exy_emmc_dump_fn;
void (*volatile exy_diag_fill_fn)(void);
void (*volatile exy_fb_debug_fn)(uint32_t *);
static inline uint32_t timer_now(void);
static uint32_t last_feed;
volatile uint32_t wdt_feeds;
static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static inline void wr8(uintptr_t a, uint8_t v) { *(volatile uint8_t *)a = v; }
static inline void wr16(uintptr_t a, uint16_t v) { *(volatile uint16_t *)a = v; }

static inline uint32_t cur_cpu_id(void)
{
    uint32_t m;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(m));
    return m & 3u;
}

static inline uint32_t timer_now(void)
{
    return ~rd(gpt0 + TMR_CNT_RD(1));
}

static uint8_t *cpu_data_ptr(void)
{
    uintptr_t thread;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 4" : "=r"(thread));
    return *(uint8_t **)(thread + CPU_DATA_FROM_THREAD);
}

/* ---- watchdog feeding (sprd_wdt_sys.c layout, same as j3boot) ---- */
static void adi_wait(void)
{
    for (uint32_t i = 0; i < 2000u; i++) {
        if (rd(adi_ctl + 0x2cu) & (1u << 10))
            return;
    }
}

/* One owner at a time for the PMIC bus, on either core.  FIQ and IRQ stay off while it is held:
 * the watchdog feed takes it from the timer FIQ. */
static volatile uint32_t adi_lock;
uint32_t j3_adi_lock(void)
{
    uint32_t f, t, r;
    __asm__ volatile("mrs %0, cpsr\ncpsid if" : "=r"(f) :: "memory");
    __asm__ volatile("1: ldrex %0, [%2]\n cmp %0, #0\n bne 1b\n mov %0, #1\n"
                     " strex %1, %0, [%2]\n cmp %1, #0\n bne 1b\n dmb ish\n"
                     : "=&r"(t), "=&r"(r) : "r"(&adi_lock) : "cc", "memory");
    return f;
}
void j3_adi_unlock(uint32_t f)
{
    __asm__ volatile("dmb ish" ::: "memory");
    adi_lock = 0;
    __asm__ volatile("dsb\nmsr cpsr_c, %0" :: "r"(f) : "memory");
}

static void adi_wr(uint32_t off, uint16_t v)
{
    adi_wait();
    wr(adi_slave + off, (uint32_t)v);
    adi_wait();
}

static void wdt_load_ap(uint32_t ticks)
{
    wr(wdt_ap + WDT_LOAD_HIGH, (ticks >> 16) & 0xffffu);
    wr(wdt_ap + WDT_LOAD_LOW, ticks & 0xffffu);
    for (uint32_t i = 0; i < 10000u; i++)
        if (!(rd(wdt_ap + WDT_INT_RAW) & WDT_LOAD_BUSY))
            break;
}

static void wdt_load_ca7(uint32_t ticks)
{
    wr(wdt_ca7 + WDT_LOAD_HIGH, (ticks >> 16) & 0xffffu);
    wr(wdt_ca7 + WDT_LOAD_LOW, ticks & 0xffffu);
    wr(wdt_ca7 + WDT_IRQ_HIGH, (ticks >> 16) & 0xffffu);
    wr(wdt_ca7 + WDT_IRQ_LOW, ticks & 0xffffu);
    for (uint32_t i = 0; i < 10000u; i++)
        if (!(rd(wdt_ca7 + WDT_INT_RAW) & WDT_LOAD_BUSY))
            break;
}

volatile uint32_t j3_restarting;     /* set by j3_restart_recovery in buttons.c: stop feeding */

static void wdt_feed(void)
{
    if (!wdt_ap || j3_restarting)
        return;
    /* chip watchdog on ADI (WDT at ADI slave +0x40) */
    uint32_t f = j3_adi_lock();
    adi_wr(WDT_LOCK + 0x40u, WDT_UNLOCK);
    adi_wr(WDT_LOAD_HIGH + 0x40u, (WDT_TICKS >> 16) & 0xffffu);
    adi_wr(WDT_LOAD_LOW + 0x40u, WDT_TICKS & 0xffffu);
    j3_adi_unlock(f);
    wdt_load_ap(WDT_TICKS);
    wdt_load_ca7(WDT_TICKS);
    wdt_feeds++;
}

/* ---- AIC-over-GICv2 translation ---- */
static uint32_t aic_config;

static uint32_t aic_bits(uint32_t w, uint32_t v)
{
    if (w == 0 || w >= GIC_WORDS)
        return 0;
    /* GIC ID60 (timer0) and ID63 (debug SYSCNT) are Group-0 FIQs,
     * not AIC sources. */
    if (w == TIMER_IRQ_ID / 32u)
        v &= ~((1u << (TIMER_IRQ_ID % 32u)) | (1u << (TIMER1_IRQ_ID % 32u)) | (1u << (DEBUG_IRQ_ID % 32u)));
    return v;
}

static uint32_t aic_iack(void)
{
    uintptr_t my_gicc = gicc;
    for (;;) {
        uint32_t iar = rd(my_gicc + GICC_IAR), id = iar & 0x3ffu;
        if (id == 1023u)
            return 0;
        if (id == TIMER_IRQ_ID || id == TIMER1_IRQ_ID || id == DEBUG_IRQ_ID) { /* group 0 FIQ: leave it */
            wr(gicd + GICD_ISPENDR + 4u * (id / 32u), 1u << (id % 32u));
            wr(my_gicc + GICC_EOIR, iar);
            return 0;
        }
        if (id < 16u) {
            wr(my_gicc + GICC_EOIR, iar);
            return AIC_IACK_IPI | AIC_IACK_OTHER;
        }
        if (id < 32u) {
            wr(my_gicc + GICC_EOIR, iar);
            continue;
        }
        wr(gicd + GICD_ICENABLER + 4u * (id / 32u), 1u << (id % 32u));
        wr(my_gicc + GICC_EOIR, iar);
        return AIC_IACK_HW | (id - 32u);
    }
}

LATE uint32_t exy_aic_read(void *self, uint32_t off)
{
    (void)self;
    uint32_t v = 0, w = (off & 0x7fu) / 4u + 1u;
    if (off == AIC_INFO)
        v = ((exy_ncpus - 1u) << 16) | AIC_EXT_INTS;
    else if (off == AIC_CONFIG)
        v = aic_config;
    else if (off == AIC_WHOAMI)
        v = cur_cpu_id();
    else if (off == AIC_IACK)
        v = aic_iack();
    else if (off >= AIC_TARGET && off < AIC_TARGET + 4u * AIC_EXT_INTS) {
        uint32_t id = (off - AIC_TARGET) / 4u + 32u;
        v = (id == TIMER_IRQ_ID || id == DEBUG_IRQ_ID) ? 1u : id == TIMER1_IRQ_ID ? 2u :
            (id < 32u * GIC_WORDS ? *(volatile uint8_t *)(gicd + GICD_ITARGETSR + id) : 0);
    } else if (off >= AIC_MASK_SET && off < AIC_MASK_CLR + 0x80u)
        v = w < GIC_WORDS ? ~rd(gicd + GICD_ISENABLER + 4u * w) : ~0u;
    else if ((off >= AIC_HW_STATE && off < AIC_HW_STATE + 0x80u) ||
             (off >= AIC_SW_SET && off < AIC_SW_CLR + 0x80u))
        v = w < GIC_WORDS ? rd(gicd + GICD_ISPENDR + 4u * w) : 0;
    return v;
}

LATE void exy_aic_write(void *self, uint32_t off, uint32_t v)
{
    (void)self;
    uint32_t w = (off & 0x7fu) / 4u + 1u;
    if (off == AIC_CONFIG)
        aic_config = v;
    else if (off == AIC_IPI_SET) {
        uint32_t me = cur_cpu_id();
        uint32_t mask = (v & 0x0fu) | ((v & 0x80000000u) ? (1u << me) : 0u);
        if (!mask)
            mask = 1u << me;
        __asm__ volatile("dsb" ::: "memory");
        wr(gicd + GICD_SGIR, (mask << 16) | (1u << 15) | IPI_SGI);
    } else if (off >= AIC_TARGET && off < AIC_TARGET + 4u * AIC_EXT_INTS) {
        uint32_t id = (off - AIC_TARGET) / 4u + 32u;
        if (id != TIMER_IRQ_ID && id != TIMER1_IRQ_ID && id != DEBUG_IRQ_ID && id < 32u * GIC_WORDS)
            wr8(gicd + GICD_ITARGETSR + id, v & 0xffu);
    } else if (off >= AIC_SW_SET && off < AIC_SW_SET + 0x80u) {
        uint32_t b = aic_bits(w, v);
        if (w < GIC_WORDS && b)
            wr(gicd + GICD_ISPENDR + 4u * w, b);
    } else if (off >= AIC_SW_CLR && off < AIC_SW_CLR + 0x80u) {
        uint32_t b = aic_bits(w, v);
        if (w < GIC_WORDS && b)
            wr(gicd + GICD_ICPENDR + 4u * w, b);
    } else if (off >= AIC_MASK_SET && off < AIC_MASK_SET + 0x80u) {
        uint32_t b = aic_bits(w, v);
        if (w < GIC_WORDS && b)
            wr(gicd + GICD_ICENABLER + 4u * w, b);
    } else if (off >= AIC_MASK_CLR && off < AIC_MASK_CLR + 0x80u) {
        /* No AIC SPI is routed yet (empty allow list); never touch timer FIQ. */
    }
}

void exy_irq(void *target, void *refcon, void *nub, int source)
{
    (void)target; (void)refcon; (void)nub; (void)source;
    exy_dbg[15]++;
    for (uint32_t ev; (ev = aic_iack()) != 0; ) {
        if (ev == (AIC_IACK_IPI | AIC_IACK_OTHER))
            cpu_signal_handler();
    }
}

static void fb_putc(char c)
{
    fbcon_putc(c);
    j3_ramlog_putc(c);
}

static void fb_puts(const char *s)
{
    while (*s)
        fb_putc(*s++);
}

static void fb_puthex(uint32_t v)
{
    static const char hx[] = "0123456789abcdef";
    fb_puts("0x");
    for (int i = 28; i >= 0; i -= 4)
        fb_putc(hx[(v >> i) & 15u]);
}

/* Late re-map of low-address peripherals into the kernel high VA space.
 * During __ARM_USER_PROTECT__ copyin/out, TTBR0 points at the user page
 * table and only TTBR1 (kernel high VAs) stays accessible.  The FIQ
 * handler must access GIC and GPTIMER0 through these high VAs or a timer
 * FIQ inside copyin faults at the identity address. */
void exy_remap_periph(void);
void (*volatile exy_remap_periph_fn)(void);
static uint32_t periph_remapped;

void exy_remap_periph(void)
{
    if (periph_remapped)
        return;
    uintptr_t ngicd = ml_io_map(GICD_PA, 0x1000);
    uintptr_t ngicc = ml_io_map(GICC_PA, 0x1000);
    uintptr_t ngpt0 = ml_io_map(GPTIMER0_PA, 0x1000);
    uintptr_t nsc = ml_io_map(SYSCNT_PA, 0x1000);
    if (!ngicd || !ngicc || !ngpt0 || !nsc)
        return;
    gicd = ngicd;
    gicc = ngicc;
    gpt0 = ngpt0;
    syscnt = nsc;
    uint8_t *cpu = cpu_data_ptr();
    if (cpu)
        *(volatile uint32_t *)(cpu + 0x84) = (uint32_t)gpt0;
    periph_remapped = 1;
}

/* ---- timer / GIC init (replaces pe_arm_init_timer AIC setup) ---- */
uintptr_t exy_timer_init(uintptr_t aic_unused)
{
    (void)aic_unused;

    if (!exy_fb_ready) {
        /* FB is identity-mapped by the XNU entry MMU patch (0x9eb00000). */
        fb_va = FB_PA;
        fbcon_attach((uint32_t *)fb_va);
        exy_fb_putc = (void (*)(char))((uintptr_t)fbcon_putc | 1u);
        exy_fb_ready = 1;
        for (uint32_t i = 0; i < exy_early_len; i++)
            fbcon_putc(exy_early_buf[i]);
        exy_early_len = 0;
    }

    fb_puts("\n[j3xnu] exy_timer_init entered\n");
    /* The entry stub identity-maps these 1 MiB peripheral sections
     * uncached in the kernel L1 table; avoid ml_io_map here (its early
     * map returned a non-writable VA 0xC9C0D000 and took a write
     * permission fault in Run 19). */
    gicd = GICD_PA;
    fb_puts(" gicd="); fb_puthex((uint32_t)gicd); fb_puts("\n");
    gicc = GICC_PA;
    fb_puts(" gicc="); fb_puthex((uint32_t)gicc); fb_puts("\n");
    gpt0 = GPTIMER0_PA;
    syscnt = SYSCNT_PA;
    fb_puts(" gpt0="); fb_puthex((uint32_t)gpt0); fb_puts("\n");
    wdt_ap = WDT_AP_PA;
    wdt_ca7 = WDT_CA7_PA;
    adi_ctl = ADI_CTL_PA;
    adi_slave = ADISLAVE_PA;

    /* timer1: free-running 32.768 kHz timebase (loader may have started it) */
    if (!(rd(gpt0 + TMR_CTL(1)) & 0x80u)) {
        wr(gpt0 + TMR_CTL(1), 0x140u);
        wr(gpt0 + TMR_LOAD(1), 0xffffffffu);
        wr(gpt0 + TMR_CTL(1), 0x140u);
        wr(gpt0 + TMR_CTL(1), 0x1c0u);
    }
    /* timer0: one-shot decrementer, interrupt cleared, disarmed */
    wr(gpt0 + TMR_CTL(0), 0);
    wr(gpt0 + TMR_INT(0), 0x8u);
    wr(gpt0 + TMR_INT(0), 0x1u);

    /* GICv2: all SPIs/IPIs Group 1, timer ID 60 Group 0 priority 0. */
    wr(gicd + GICD_CTLR, 0);
    uint32_t regs = (rd(gicd + GICD_TYPER) & 0x1fu) + 1u;
    if (regs > 8u)
        regs = 8u;
    for (uint32_t i = 0; i < regs; i++) {
        wr(gicd + GICD_ICENABLER + 4u * i, ~0u);
        wr(gicd + GICD_ICPENDR + 4u * i, ~0u);
        wr(gicd + GICD_IGROUPR + 4u * i, ~0u);
    }
    for (uint32_t i = 0; i < 8u * regs; i++)
        wr(gicd + GICD_IPRIORITYR + 4u * i, 0x80808080u);
    wr(gicd + GICD_IGROUPR + 4u * (TIMER_IRQ_ID / 32u),
       rd(gicd + GICD_IGROUPR + 4u * (TIMER_IRQ_ID / 32u)) &
       ~(1u << (TIMER_IRQ_ID % 32u)));
    wr8(gicd + GICD_IPRIORITYR + TIMER_IRQ_ID, 0x00);
    wr8(gicd + GICD_ITARGETSR + TIMER_IRQ_ID, 0x01u); /* target CPU0 */
    wr(gicd + GICD_CTLR, 3u);
    wr(gicc + GICC_PMR, 0xf0u);
    wr(gicc + GICC_CTLR, 0x0fu);   /* EnableGrp0|Grp1|AckCtl|FIQEn */
    wr(gicd + GICD_ISENABLER + 4u * (TIMER_IRQ_ID / 32u),
       1u << (TIMER_IRQ_ID % 32u));
    wr(gicd + GICD_ISENABLER, 1u << IPI_SGI);

    uint8_t *cpu = cpu_data_ptr();
    if (cpu && !*(void **)(cpu + CPU_IRQ_HANDLER))
        *(void **)(cpu + CPU_IRQ_HANDLER) = (void *)exy_irq;

    {
        const char *msg = "[j3xnu] GICv2+GPTIMER0 up\n";
        while (*msg)
            fbcon_putc(*msg++);
    }

    last_feed = timer_now();
    exy_diag_fill_fn = exy_diag_fill_drv;
    exy_fb_debug_fn = fb_debug_state;
    exy_remap_periph_fn = exy_remap_periph;
    wdt_feed();
    {
        volatile uint32_t *meta = (volatile uint32_t *)(uintptr_t)FIQ_RING_META;
        for (uint32_t i = 0; i < 48u; i++)
            meta[i] = 0;
        meta[0] = FIQ_RING_MAGIC;
        volatile uint32_t *ring = (volatile uint32_t *)(uintptr_t)FIQ_RING_BASE;
        for (uint32_t i = 0; i < FIQ_RING_SLOTS * FIQ_RING_WORDS; i++)
            ring[i] = 0;
        volatile uint32_t *win = (volatile uint32_t *)(uintptr_t)FIQ_WIN_BASE;
        for (uint32_t i = 0; i < FIQ_WIN_SLOTS * FIQ_RING_WORDS; i++)
            win[i] = 0;
        volatile uint32_t *sha = (volatile uint32_t *)(uintptr_t)0x9ff60000u;
        for (uint32_t i = 0; i < 128u; i++)
            sha[i] = 0;
        volatile uint32_t *gap = (volatile uint32_t *)(uintptr_t)0x9ff61000u;
        for (uint32_t i = 0; i < 128u; i++)
            gap[i] = 0;
        gap[0] = 0x47415031u; /* "GAP1" */
    }
    return gpt0;
}

/* ---- timer callbacks ---- */
static uint32_t hb_count;
static uint32_t hb_x = 60u;
static void hb_tick(void)
{
    if (exy_display_active)
        return;
    /* Moving 4x4 green block on row 1268..1271: if it keeps moving while
     * logs are stopped, XNU timer/FIQ ticks are alive. */
    hb_count++;
    if (hb_count & 1u)
        return;
    uint32_t old = hb_x;
    hb_x += 6u;
    if (hb_x > 650u)
        hb_x = 60u;
    volatile uint32_t *fb = (volatile uint32_t *)(uintptr_t)FB_PA;
    for (uint32_t yy = 1268u; yy < 1276u; yy++) {
        volatile uint32_t *row = fb + yy * 720u;
        for (uint32_t dx = 0; dx < 8u; dx++) {
            row[old + dx] = 0xff000000u;
            row[hb_x + dx] = 0xff00ff00u;
        }
    }
}

void exy_set_decrementer(uint32_t v, uint32_t b, uint32_t c, uint8_t *cpu)
{
    (void)b; (void)c;
    uint32_t id = *(volatile uint16_t *)cpu & 3u;
    if (id >= 4u)
        id = 0;
    /* Clamp: >= 2 ticks, at most 1 s so idle never starves the watchdog. */
    if (v < 2u)
        v = 2u;
    if (v > 32768u)
        v = 32768u;
    *(volatile uint32_t *)(cpu + CPU_DECREMENTER) = v;
    uint32_t now = timer_now();
    exy_deadline[id] = (uint64_t)now + v;

    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr\ncpsid if" : "=r"(cpsr) :: "memory");
    uintptr_t t = id == 1u && apt0 ? apt0 : gpt0;
    /* Samsung waits for the last load to reach the 32 kHz side (bit 4 = busy).  Core 0 has worked
     * without it, but its debug timer also re-arms it four times a second. */
    if (t == apt0)
        for (uint32_t i = 0; i < 2000u && (rd(t + TMR_INT(0)) & 0x10u); i++)
            ;
    wr(t + TMR_CTL(0), 0);
    uint32_t im = rd(t + TMR_INT(0));
    wr(t + TMR_INT(0), im | 0x8u);
    wr(t + TMR_LOAD(0), v);
    wr(t + TMR_INT(0), 0x1u);
    wr(t + TMR_CTL(0), 0x80u);   /* enable, one-shot */
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
    if (id)
        return;                  /* core 0 feeds the watchdog and draws the heartbeat */

    if ((uint32_t)(now - last_feed) >= 16384u) {
        last_feed = now;
        wdt_feed();
    }
    hb_tick();

}

/* ---- CPU hooks (single core bring-up) ---- */
void exy_cpu_signal(void *source, void *target)
{
    (void)source;
    int dst = exy_ncpus > 1u ? j3_find_cpu(target) : -1;
    uint32_t me = dst >= 0 ? (uint32_t)dst : cur_cpu_id();
    __asm__ volatile("dsb" ::: "memory");
    wr(gicd + GICD_SGIR, ((1u << me) << 16) | (1u << 15) | IPI_SGI);
}

void exy_cpu_quiesce(void *self)
{
    (void)self;
}

/* Core 1's own one-shot timer: a group 0 interrupt (FIQ), like core 0's, sent to core 1 only. */
LATE void exy_smp_timer_init(void)
{
    uintptr_t aon = ml_io_map(AON_APB_PA, 0x2000), t = ml_io_map(APTIMER0_PA, 0x1000);
    uint32_t w = 4u * (TIMER1_IRQ_ID / 32u), b = 1u << (TIMER1_IRQ_ID % 32u);
    if (!aon || !t)
        return;
    exy_rtc_eb_before = rd(aon + AON_RTC_EB);
    wr(aon + AON_EB0_SET, 1u << 12);
    wr(aon + AON_EB0_SET + AON_RTC_EB, 1u << 5);
    __asm__ volatile("dsb" ::: "memory");
    wr(t + TMR_CTL(0), 0);
    wr(t + TMR_INT(0), 0x8u);
    wr(gicd + GICD_ICENABLER + w, b);
    wr(gicd + GICD_IGROUPR + w, rd(gicd + GICD_IGROUPR + w) & ~b);
    wr8(gicd + GICD_IPRIORITYR + TIMER1_IRQ_ID, 0x00);
    wr8(gicd + GICD_ITARGETSR + TIMER1_IRQ_ID, 0x02u);
    apt0 = t;
    __asm__ volatile("dsb" ::: "memory");
    wr(gicd + GICD_ISENABLER + w, b);
}

/* ---- time hooks: fixed 2016 epoch + uptime (no IORTC / RTC driver) ---- */
uint32_t exy_gmt_time(void)
{
    return 1471600000u + (timer_now() >> 15);
}

void exy_set_gmt_time(uint32_t sec)
{
    (void)sec;
}

int exy_get_utc_time(void *self, uint32_t *sec, uint32_t *usec)
{
    (void)self;
    if (sec)
        *sec = exy_gmt_time();
    if (usec)
        *usec = 0;
    return 0;
}

void exy_set_utc_time(void *self, uint32_t sec, uint32_t usec)
{
    (void)self; (void)sec; (void)usec;
}

/* ---- halt/restart: keep the panic screen visible, feed watchdog ---- */
extern volatile uint32_t exy_early_len;
extern void (*volatile exy_panic_snap_fn)(void);
void (*volatile j3_halt_fn)(void);   /* set by buttons.c */
int exy_halt_restart(unsigned type)
{
    (void)type;
    if (j3_halt_fn)
        j3_halt_fn();                   /* does not return if a restart to TWRP was asked for */
    {
        const char *m = "\n[j3xnu] halt_restart (panic)\n";
        while (*m)
            j3_ramlog_putc(*m++);
        rl_dsb();
    }
    if (exy_panic_snap_fn)
        exy_panic_snap_fn();
    if (!gpt0)
        for (;;)
            ;
    uint32_t last = timer_now();
    for (;;) {
        uint32_t now = timer_now();
        if ((uint32_t)(now - last) >= 16384u) {
            last = now;
            wdt_feed();
        }
    }
}

void exy_amfi_init_tc(void **head)
{
    *head = exy_tc_head;
}
