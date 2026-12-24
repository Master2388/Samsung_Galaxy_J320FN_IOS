/*
 * Second CPU core (Cortex-A7 core 1) for the iPhone4,1 kernel on SC9830.
 *
 * Kernel side (cpu_data lookup, entry through start_cpu at 0x800c7010) follows m0xnu (GPL-3.0),
 * where the same kernel runs on four cores.  Power-on order: Samsung's platsmp.c.
 * Only used when the boot arguments ask for more than one CPU (exy_ncpus, set by mkxnu_j3.py).
 */
#include <stdint.h>

#define AP_AHB_PA      0x20e00000u
#define CA7_RST_SET    0x08u        /* bit n: core n held in reset */
#define HOLDING_PEN    0x14u        /* bit n: core n may leave the boot ROM */
#define CPU_JUMP       0x18u        /* + 4n: address the boot ROM jumps to */
#define PMU_PA         0x402b0000u
#define PD_C1_CFG      0x08u
#define PD_AUTO        (1u << 24)
#define PD_FORCE_OFF   (1u << 25)
#define PD_DELAYS      ((4u << 16) | (4u << 8) | 4u)
#define PWR_STATUS0    0xbcu

#define CPU_DATA_ENTRIES (*(uint32_t **)0x803e60b0u)   /* {pa, va, 0, 0} per CPU */
#define KERN_FAILURE   5

typedef uintptr_t (*ml_io_map_t)(uintptr_t pa, uint32_t size);
#define ml_io_map ((ml_io_map_t)0x800c0bf5)

extern uintptr_t syscnt;
extern volatile uint32_t putc_smp;            /* shim.c: lock the console from now on */
extern volatile uint32_t exy_fiq_sample[8];    /* fiq.S: [4 + n] counts core n's timer interrupts */
extern uint32_t exy_ncpus, exy_rtc_eb_before;
extern volatile uint32_t exy_apt_ticks;       /* fiq.S */
extern void exy_emmc_publish(volatile uint32_t *w);
extern void exy_smp_timer_init(void);
extern void exy_smp_entry(void);

uint32_t exy_smp_boot_info[5] __attribute__((aligned(64))) = {
    0x00020001u, 0x80000000u, 0x80000000u, 0u, 0u  /* memory size, page tables: mkxnu_j3.py */
};
uint32_t exy_smp_cpu_data_pa[4] __attribute__((aligned(64)));
volatile uint32_t exy_smp_entered[4] __attribute__((aligned(64)));
volatile uint32_t exy_smp_status[4];    /* step reached, reset reg, power config, power status */

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

/* Core 1 starts with its caches off, so what it reads must be in RAM. */
static void clean(const volatile void *p, uint32_t len)
{
    uintptr_t a = (uintptr_t)p & ~63u, e = (uintptr_t)p + len;
    for (; a < e; a += 64u)
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(a) : "memory");
    __asm__ volatile("dsb" ::: "memory");
}

static void delay_ms(uint32_t ms)
{
    uint32_t t = rd(syscnt + 0x0cu);
    for (uint32_t i = 0; i < 20000000u && rd(syscnt + 0x0cu) - t <= ms; i++)
        ;
}

/* For tools/iosbin/j3probe.c, in the commpage after the buttons.  Steps: 1 asked to start,
 * 2 data ready, 3 powered but silent, 4 running our entry code.  Core 1's timer count rising
 * afterwards shows that iOS itself is running on it. */
#define SMP_SHARE_OFF 0xfe0u
#define SMP_MAGIC     0x4a33534du /* J3SM */
#define commpage_ptr (*(uint8_t *volatile *)0x80457114)
void j3_smp_publish(void)
{
    volatile uint32_t *w = (volatile uint32_t *)commpage_ptr;
    if (!w)
        return;
    exy_emmc_publish(w + 0xfb0u / 4u);
    w += SMP_SHARE_OFF / 4u;
    w[2] = exy_smp_status[0];
    w[3] = exy_apt_ticks;       /* logged as "rst": interrupts from core 1's own timer */
    w[4] = exy_rtc_eb_before;   /* logged as "pd": bit 5 clear = that timer had no clock */
    w[5] = exy_smp_status[3];
    w[1] = exy_ncpus;
    w[6] = exy_fiq_sample[4];
    w[7] = exy_fiq_sample[5];
    w[0] = SMP_MAGIC;
}

/* What is switched on, for j3probe's line [J3N] (Run 221).  Only reads, and only registers that stay on.
 * Power: PMU 0xbc to 0xc4, four bits per part of the chip, 0 = on, 7 = off (__regs_pmu_apb_rf.h in Samsung's source). */
extern volatile uint32_t j3_chip_log;
volatile uint32_t exy_rest;                                     /* idle cores may rest (taps.S) */
static uintptr_t rest_va[2];
static uint32_t rest_rd(uint32_t b, uint32_t off) { return rd(rest_va[b] + off); }
static void rest_wr(uint32_t b, uint32_t off, uint32_t v) { wr(rest_va[b] + off, v); __asm__ volatile("dsb" ::: "memory"); }
#include "rest.h"
static int rest_maps(void)
{
    if (!rest_va[0])
        rest_va[0] = ml_io_map(AP_AHB_PA, 0x4000u);
    if (!rest_va[1])
        rest_va[1] = ml_io_map(PMU_PA, 0x4000u);
    return rest_va[0] && rest_va[1];
}
/* disp.c, 60 times a second */
void j3_rest_care(uint32_t dark)
{
    if (rest_maps())
        exy_rest = rest_tick(dark);
}

/* From the idle routine (taps.S), interrupts masked: one that is waiting ends the WFI but is only taken later.  What it is can be read
 * without taking it: GICC_HPPIR, and for the second group, which the first answers with 1022, GICC_AHPPIR. */
extern uintptr_t gicc, gpt0;
static struct rest_log rest_logs[2];
extern uint32_t decr_kept[2];
void exy_rest_wait(void)
{
    uint32_t core, isr, key, t = rd(gpt0 + 0x30u);     /* counts down, 1/32768 s */
    __asm__ volatile("dsb\n\twfi" ::: "memory");
    __asm__ volatile("mrc p15, 0, %0, c12, c1, 0" : "=r"(isr));
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(core));
    key = rd(gicc + 0x18u) & 0x3ffu;
    if (key == 1022u)
        key = rd(gicc + 0x28u) & 0x3ffu;
    rest_note(&rest_logs[core & 1u], key | (isr & 0x80u) << 3 | (isr & 0x40u) << 5, t - rd(gpt0 + 0x30u));
}

void j3_power_read(uint64_t *out)
{
    static const struct { uint32_t pa; uint16_t off[6]; uint8_t n; } from[4] = {
        { PMU_PA,      { 0xbcu, 0xc0u, 0xc4u, 0xb4u, 0xb0u, 0xd4u }, 6 },  /* power of the parts, modem asleep, resets, asleep */
        { 0x402e0000u, { 0x00u, 0x04u, 0x10u, 0x44u }, 4 },                /* always-on clocks, 32 kHz clocks, processor clock */
        { AP_AHB_PA,   { 0x00u }, 1 },                                     /* clocks: display, DSI, storage ... */
        { 0x71300000u, { 0x00u }, 1 },                                     /* clocks: serial ports, I2C ... */
    };
    static uintptr_t va[4];
    uint32_t i, k, n = 0;
    for (i = 0; i < 4u; i++) {
        if (!va[i])
            va[i] = ml_io_map(from[i].pa, 0x1000u);
        for (k = 0; k < from[i].n; k++)
            out[n++] = va[i] ? rd(va[i] + from[i].off[k]) : 0xffffffffu;
    }
    /* The words 1 to 10 hardly ever change, so of three calls one shows them and two show the rest (Run 223), marked in word 5.
     * 0x5731, 0x5732: settings before the first rest, now; state << 8; word 10 = rests of core 0.  Now and then.
     * 0x5733, 0x5734 (Run 224): core 0, core 1; words 1 to 4, 6 to 9: what ended its rests, key << 20 | times / 16 (rest_note);
     * low half of word 5: how many reasons are not 0, and << 4 the timer interrupts kept (decr.h), / 16; word 10: how long it rested, 1/32 s. */
    static uint32_t turn;
    k = turn % 3u;
    if (k && turn % 24u >= 3u) {
        const struct rest_log *l = &rest_logs[k - 1u];
        uint32_t used = 0;
        for (i = 0; i < REST_WHY; i++) {
            out[i < 4u ? 1u + i : 2u + i] = l->key[i] << 20 | (l->n[i] >> 4 & 0xfffffu);
            used += l->n[i] != 0;
        }
        used |= (decr_kept[k - 1u] >> 4 & 0xfffu) << 4;      /* Run 225: timer interrupts kept, / 16 (decr.h) */
        out[5] = 0x57320000u + (k << 16) + used;
        out[10] = l->ticks >> 10;
        k = 0;
    }
    turn++;
    if (k && rest_maps()) {
        rest_look();
        for (i = 0; i < 8u; i++) {      /* registers 3 and 4 (one bit each) are in the mark */
            static const uint8_t which[8] = { 0, 1, 2, 5, 6, 7, 8, 9 };
            n = i < 4u ? 1u + i : 2u + i;
            out[n] = k == 1u ? rest.was[which[i]] : rest_rd(rest_reg[which[i]].block, rest_reg[which[i]].off);
        }
        out[5] = 0x57300000u | k << 16 | rest.state << 8 | exy_rest << 4 |
                 ((k == 1u ? rest.was[3] : rest_rd(0, 0x44u)) & 1u) | ((k == 1u ? rest.was[4] : rest_rd(0, 0x48u)) & 1u) << 1;
        out[10] = rest_logs[0].all;
    }
    out[11] = j3_chip_log;              /* since Run 222, in place of the serial port clocks: the graphics chip's sleep (chip.h) */
    out[12] = exy_fiq_sample[4];        /* timer interrupts of each core */
    out[13] = exy_fiq_sample[5];
    out[14] = exy_apt_ticks;            /* those of core 1 that iOS asked for */
    out[15] = rd(syscnt + 0x0cu);       /* ms */
}

int j3_find_cpu(void *iocpu)
{
    uint32_t *e = CPU_DATA_ENTRIES;
    for (int i = 0; e && iocpu && i < 4; i++) {
        uint8_t *va = (uint8_t *)(uintptr_t)e[i * 4 + 1];
        if (va && *(void **)(va + 0x2c) == iocpu)
            return i;
    }
    return -1;
}

int exy_cpu_start(void *self, uint32_t start_pa, uint32_t arg_pa)
{
    (void)start_pa; (void)arg_pa;
    int cpu = j3_find_cpu(self);
    if (cpu == 0)
        return 0;
    if (cpu != 1 || exy_smp_status[0])
        return KERN_FAILURE;            /* only core 1 has a timer here, and it starts once */
    exy_smp_status[0] = 1;
    putc_smp = 1;

    uint32_t *e = CPU_DATA_ENTRIES;
    uint8_t *cpu0 = (uint8_t *)(uintptr_t)e[1], *cpu1 = (uint8_t *)(uintptr_t)e[5];
    uintptr_t ahb = ml_io_map(AP_AHB_PA, 0x1000), pmu = ml_io_map(PMU_PA, 0x1000);
    if (!cpu0 || !e[4] || !ahb || !pmu)
        return KERN_FAILURE;

    /* timer callbacks, timebase address and interrupt handler, as on core 0 */
    for (uint32_t off = 0x74u; off <= 0x88u; off += 4u)
        *(uint32_t *)(cpu1 + off) = *(uint32_t *)(cpu0 + off);
    if (!*(uint32_t *)(cpu1 + 0xbcu))
        *(uint32_t *)(cpu1 + 0xbcu) = *(uint32_t *)(cpu0 + 0xbcu);
    exy_smp_timer_init();

    exy_smp_cpu_data_pa[1] = e[4];
    clean(cpu1, 0x2c0u);
    clean((void *)0x800c7440u, 4u);     /* start_cpu's jump target, filled in at run time */
    clean((void *)exy_smp_boot_info[4], 0x8000u);
    clean(exy_smp_boot_info, sizeof(exy_smp_boot_info));
    clean(exy_smp_cpu_data_pa, sizeof(exy_smp_cpu_data_pa));
    clean(exy_smp_entered, sizeof(exy_smp_entered));
    /* core 1 updates this line with its caches off: drop our copy */
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 1\ndsb" :: "r"(exy_smp_entered) : "memory");
    exy_smp_status[0] = 2;

    wr(ahb + CPU_JUMP + 4u, (uint32_t)(uintptr_t)exy_smp_entry & ~3u);
    wr(ahb + HOLDING_PEN, rd(ahb + HOLDING_PEN) | 2u);
    wr(ahb + CA7_RST_SET, rd(ahb + CA7_RST_SET) | 2u);
    wr(pmu + PD_C1_CFG, PD_DELAYS);
    wr(pmu + PD_C1_CFG, PD_DELAYS | PD_AUTO);
    __asm__ volatile("dsb" ::: "memory");
    delay_ms(1);
    exy_smp_status[1] = rd(ahb + CA7_RST_SET);
    exy_smp_status[2] = rd(pmu + PD_C1_CFG);
    if ((exy_smp_status[2] & PD_FORCE_OFF) || !(exy_smp_status[1] & 2u))
        return KERN_FAILURE;            /* registers did not take: leave the core off */
    wr(ahb + CA7_RST_SET, rd(ahb + CA7_RST_SET) & ~2u);
    __asm__ volatile("dsb\nsev" ::: "memory");

    for (int i = 0; i < 100; i++) {
        __asm__ volatile("mcr p15, 0, %0, c7, c6, 1\ndsb" :: "r"(exy_smp_entered) : "memory");
        if (exy_smp_entered[1])
            break;
        delay_ms(1);
    }
    exy_smp_status[3] = rd(pmu + PWR_STATUS0);
    exy_smp_status[0] = exy_smp_entered[1] ? 4 : 3;
    return exy_smp_entered[1] ? 0 : KERN_FAILURE;
}
