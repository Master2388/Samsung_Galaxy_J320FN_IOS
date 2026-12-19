/*
 * SC9830 (Spreadtrum sp8835eb) register and memory map for the
 * Samsung Galaxy J3 (2016) SM-J320FN.
 *
 * Every address and bit below is taken from the stock Android 5.1.1
 * j3xnlte kernel described in docs/HARDWARE.md (arch/arm/boot/dts/
 * sprd-scx35l_sharkls_j3xnlte_rev05.dts and drivers/platform/sprd,
 * drivers/video/sprdfb, drivers/watchdog, drivers/clk).
 */
#ifndef J3_SOC_H
#define J3_SOC_H

#include <stdint.h>

/* ------------------------------------------------------------------ */
/* DRAM (j3xnlte DTS: memory { reg = <0x80000000 0x60000000>; })      */
/* ------------------------------------------------------------------ */
#define J3_RAM_BASE             0x80000000u
#define J3_RAM_SIZE             0x60000000u  /* 1.5 GiB */
#define J3_RAM_END              (J3_RAM_BASE + J3_RAM_SIZE)

/* Reserved regions from /memreserve/ in the stock DTS */
#define J3_SMEM_BASE            0x87800000u
#define J3_SMEM_SIZE            0x00500000u
#define J3_MODEM_BASE           0x89600000u
#define J3_MODEM_SIZE           0x04380000u
#define J3_MM_CARVEOUT_BASE     0x9b23b000u
#define J3_MM_CARVEOUT_SIZE     0x03939000u
#define J3_FB0_BASE             0x9eb74000u  /* sprd,fb_mem */
#define J3_FB0_SIZE             0x00a8c000u  /* 720*1280*4*3 */
#define J3_ION_CARVEOUT_BASE    0x9f600000u
#define J3_ION_CARVEOUT_SIZE    0x00708000u

#define J3_FB_WIDTH             720u
#define J3_FB_HEIGHT            1280u
#define J3_FB_BPP               4u
#define J3_FB_STRIDE            (J3_FB_WIDTH * J3_FB_BPP)
#define J3_FB_FRAME_BYTES       (J3_FB_WIDTH * J3_FB_HEIGHT * J3_FB_BPP)

/*
 * Page-aligned DRAM reserved by this bring-up payload for its persistent
 * text log (docs/DEBUG-WITHOUT-UART.md).  It sits above the ION carveout
 * and below the top of RAM; nothing in the stock Android memory map uses
 * 0x9ff00000..0x9ff3ffff.
 */
#define J3_LOG_BASE             0x9ff00000u
#define J3_LOG_SIZE             0x00040000u  /* 256 KiB */

/* ------------------------------------------------------------------ */
/* MMIO helpers                                                       */
/* ------------------------------------------------------------------ */
static inline uint32_t mmio_read32(uint32_t addr)
{
    return *(volatile uint32_t *)(uintptr_t)addr;
}

static inline void mmio_write32(uint32_t addr, uint32_t val)
{
    *(volatile uint32_t *)(uintptr_t)addr = val;
}

static inline uint16_t mmio_read16(uint32_t addr)
{
    return *(volatile uint16_t *)(uintptr_t)addr;
}

static inline void mmio_write16(uint32_t addr, uint16_t val)
{
    *(volatile uint16_t *)(uintptr_t)addr = val;
}

static inline uint8_t mmio_read8(uint32_t addr)
{
    return *(volatile uint8_t *)(uintptr_t)addr;
}

static inline void mmio_write8(uint32_t addr, uint8_t val)
{
    *(volatile uint8_t *)(uintptr_t)addr = val;
}

static inline void reg_set(uint32_t addr, uint32_t bits)
{
    mmio_write32(addr, mmio_read32(addr) | bits);
}

static inline void reg_clr(uint32_t addr, uint32_t bits)
{
    mmio_write32(addr, mmio_read32(addr) & ~bits);
}

static inline void reg_rmw(uint32_t addr, uint32_t clr, uint32_t set)
{
    mmio_write32(addr, (mmio_read32(addr) & ~clr) | set);
}

static inline void dsb(void) { __asm__ volatile("dsb sy" ::: "memory"); }
static inline void dmb(void) { __asm__ volatile("dmb sy" ::: "memory"); }
static inline void isb(void) { __asm__ volatile("isb sy" ::: "memory"); }
static inline void wfi(void) { __asm__ volatile("wfi" ::: "memory"); }

/* ------------------------------------------------------------------ */
/* Global clock / power gates                                         */
/* ------------------------------------------------------------------ */
/* DTS sprd-io-base: aonapb 0x402e0000, ahb 0x20e00000, apbckg 0x21500000,
 * apbreg 0x71300000, aonckg 0x402d0000, pmu 0x402b0000. */
#define AON_APB_BASE            0x402e0000u
#define REG_AON_APB_APB_EB0     (AON_APB_BASE + 0x0000u)
#define REG_AON_APB_APB_EB1     (AON_APB_BASE + 0x0004u)
#define REG_AON_APB_APB_RST0    (AON_APB_BASE + 0x0008u)
#define REG_AON_APB_APB_RST1    (AON_APB_BASE + 0x000cu)
#define REG_AON_APB_APB_RTC_EB  (AON_APB_BASE + 0x0010u)
#define REG_AON_APB_PWR_CTRL    (AON_APB_BASE + 0x0024u)
#define REG_AON_APB_BOOT_MODE   (AON_APB_BASE + 0x002cu)
#define REG_AON_APB_CHIP_ID_H   (AON_APB_BASE + 0x00f8u)
#define REG_AON_APB_CHIP_ID     (AON_APB_BASE + 0x00fcu)

/* bits of REG_AON_APB_APB_EB0 (__regs_aon_apb_rf.h) */
#define BIT_AP_SYST_EB          (1u << 10)
#define BIT_AON_TMR_EB          (1u << 11)
#define BIT_AP_TMR0_EB          (1u << 12)
#define BIT_ADI_EB              (1u << 16)
#define BIT_AP_WDG_EB           (1u << 24)
#define BIT_MM_EB               (1u << 25)
#define BIT_GPU_EB              (1u << 27)

/* bits of REG_AON_APB_APB_EB1 */
#define BIT_CA7_WDG_EB          (1u << 8)
#define BIT_AP_TMR1_EB          (1u << 9)
#define BIT_AP_TMR2_EB          (1u << 10)
#define BIT_DISP_EMC_EB         (1u << 11)

/* bits of REG_AON_APB_APB_RTC_EB */
#define BIT_AP_WDG_RTC_EB       (1u << 8)
#define BIT_CA7_WDG_RTC_EB      (1u << 9)

#define AHB_BASE                0x20e00000u
#define REG_AP_AHB_AHB_EB       (AHB_BASE + 0x0000u)
#define REG_AP_AHB_AHB_RST      (AHB_BASE + 0x0004u)
#define REG_AP_AHB_MISC_CKG_EN  (AHB_BASE + 0x0040u)
#define REG_AP_AHB_CHIP_ID      (AHB_BASE + 0x00fcu)

#define BIT_DSI_EB              (1u << 0)
#define BIT_DISPC0_EB           (1u << 1)
#define BIT_DPHY_CFG_CKG_EN     (1u << 0)
#define BIT_DPHY_REF_CKG_EN     (1u << 1)

#define AP_APB_BASE             0x71300000u
#define REG_AP_APB_APB_EB       (AP_APB_BASE + 0x0000u)
#define BIT_AP_CKG_EB           (1u << 18)

/* Display clock generator (DTS clocks node: reg 0x2150002c/30/34) */
#define APBCKG_BASE             0x21500000u
#define REG_AP_CLK_DISPC0_CFG     (APBCKG_BASE + 0x002cu)
#define REG_AP_CLK_DISPC0_DBI_CFG (APBCKG_BASE + 0x0030u)
#define REG_AP_CLK_DISPC0_DPI_CFG (APBCKG_BASE + 0x0034u)
#define REG_AP_CLK_EMMC_CFG       (APBCKG_BASE + 0x0048u)

/* eMMC host controller (DTS sdio3: reg <0x20600000>, IRQ SPI 60 = GIC 92) */
#define EMMC_BASE               0x20600000u
#define GIC_ID_EMMC             92u
/* Non-cacheable DMA scratch buffer (mapped uncached by cpu_mmu_init()). */
#define EMMC_DMA_BUF            0x9fe00000u

#define AONCKG_BASE             0x402d0000u
#define PMU_BASE                0x402b0000u

/* ------------------------------------------------------------------ */
/* GICv2 (DTS: gic@12001000 reg <0x12001000 0x1000>, <0x12002000 0x1000>) */
/* ------------------------------------------------------------------ */
#define GICD_BASE               0x12001000u
#define GICC_BASE               0x12002000u

#define GICD_CTLR               0x000u
#define GICD_TYPER              0x004u
#define GICD_IIDR               0x008u
#define GICD_IGROUPR            0x080u
#define GICD_ISENABLER          0x100u
#define GICD_ICENABLER          0x180u
#define GICD_ICPENDR            0x280u
#define GICD_IPRIORITYR         0x400u
#define GICD_ITARGETSR          0x800u
#define GICD_ICFGR              0xc00u
#define GICD_SGIR               0xf00u

#define GICC_CTLR               0x000u
#define GICC_PMR                0x004u
#define GICC_BPR                0x008u
#define GICC_IAR                0x00cu
#define GICC_EOIR               0x010u
#define GICC_RPR                0x014u
#define GICC_HPPIR              0x018u
#define GICC_IIDR               0x0fcu

#define GIC_SPURIOUS_ID         1023u
#define GIC_ID_TIMER0           60u   /* SPI 28: DTS <0 28 0> -> 28 + 32 */

/* ------------------------------------------------------------------ */
/* Timers (DTS: syscnt 0x40230000, gptimer0 0x40050000)               */
/* ------------------------------------------------------------------ */
#define SYSCNT_BASE             0x40230000u
#define GPTIMER0_BASE           0x40050000u
#define GPTIMER_STRIDE          0x20u

#define TMR_LOAD(n)             (GPTIMER0_BASE + GPTIMER_STRIDE * (n) + 0x00u)
#define TMR_VALUE(n)            (GPTIMER0_BASE + GPTIMER_STRIDE * (n) + 0x04u)
#define TMR_CTL(n)              (GPTIMER0_BASE + GPTIMER_STRIDE * (n) + 0x08u)
#define TMR_INT(n)              (GPTIMER0_BASE + GPTIMER_STRIDE * (n) + 0x0cu)
#define TMR_CNT_RD(n)           (GPTIMER0_BASE + GPTIMER_STRIDE * (n) + 0x10u)

#define TMR_MODE_ONESHOT        (0u << 6)
#define TMR_MODE_PERIODIC       (1u << 6)
#define TMR_DISABLE             (0u << 7)
#define TMR_ENABLE              (1u << 7)
#define TMR_NEW                 (1u << 8)
#define TMR_INT_EN              (1u << 0)
#define TMR_INT_CLR             (1u << 3)
#define TMR_INT_BUSY            (1u << 4)

#define GPTIMER_HZ              32768u  /* timer_sc8830.c: SCX35L fixed 32.768 kHz */
#define GPTIMER_TICK_HZ         100u    /* periodic IRQ rate we program */
#define GPTIMER_TICK_LOAD       (GPTIMER_HZ / GPTIMER_TICK_HZ)

/* Free-running clocksource: GPTIMER0 timer 1 (timer_sc8830.c SOURCE_TIMER=1) */
#define TIMER_EVENT_ID          0u
#define TIMER_CLOCKSRC_ID       1u

/* ------------------------------------------------------------------ */
/* Watchdogs (DTS wdt@40290000 reg <0x40290000>, <0x40310000>)        */
/* ------------------------------------------------------------------ */
#define AP_WDT_BASE             0x40290000u
#define CA7_WDT_BASE            0x40310000u
#define WDT_LOAD_LOW            0x00u
#define WDT_LOAD_HIGH           0x04u
#define WDT_CTRL                0x08u
#define WDT_INT_CLR             0x0cu
#define WDT_INT_RAW             0x10u
#define WDT_INT_MSK             0x14u
#define WDT_CNT_LOW             0x18u
#define WDT_CNT_HIGH            0x1cu
#define WDT_LOCK                0x20u
#define WDT_IRQ_LOAD_LOW        0x2cu
#define WDT_IRQ_LOAD_HIGH       0x30u

#define WDT_CTRL_INT_EN         (1u << 0)
#define WDT_CTRL_CNT_EN         (1u << 1)
#define WDT_CTRL_NEW_VER        (1u << 2)
#define WDT_CTRL_RST_EN         (1u << 3)
#define WDT_INT_CLEAR_BIT       (1u << 0)
#define WDT_LOAD_BUSY_BIT       (1u << 4)
#define WDT_UNLOCK_KEY          0xe551u
#define WDT_CLK_HZ              32768u

/* ADI bus (DTS adi@40030000, adi_bus@40038000) and chip watchdog */
#define ADI_CTL_BASE            0x40030000u
#define ADI_CHNL_PRI            (ADI_CTL_BASE + 0x08u)
#define ADI_RD_CMD              (ADI_CTL_BASE + 0x24u)
#define ADI_RD_DATA             (ADI_CTL_BASE + 0x28u)
#define ADI_FIFO_STS            (ADI_CTL_BASE + 0x2cu)
#define ADI_FIFO_EMPTY          (1u << 10)
#define ADI_RD_BUSY             (1u << 31)

#define ADISLAVE_BASE           0x40038000u  /* DTS adi_bus */
#define ANA_WDG_BASE            (ADISLAVE_BASE + 0x0040u)
#define ANA_GLB_BASE            (ADISLAVE_BASE + 0x0800u)
#define ANA_REG_GLB_ARM_MODULE_EN (ANA_GLB_BASE + 0x0000u)
#define ANA_REG_GLB_RTC_CLK_EN  (ANA_GLB_BASE + 0x0008u)
#define ANA_REG_GLB_POR_RST_MONITOR (ANA_GLB_BASE + 0x00e8u)
#define ANA_BIT_WDG_EN          (1u << 2)   /* BIT_ANA_WDG_EN */
#define ANA_BIT_RTC_WDG_EN      (1u << 2)   /* BIT_RTC_WDG_EN */

/* ------------------------------------------------------------------ */
/* Display controller (SPRD DISPC0) and MIPI DSI host                 */
/* DTS fb@20800000 reg <0x20800000 0x1000>, <0x21800000 0x1000>       */
/* ------------------------------------------------------------------ */
#define DISPC_BASE              0x20800000u
#define DSI_BASE                0x21800000u

#define DISPC_CTRL              0x0000u
#define DISPC_SIZE_XY           0x0004u
#define DISPC_RSTN              0x0008u
#define DISPC_BUF_THRES         0x000cu
#define DISPC_STS               0x0010u
#define DISPC_BG_COLOR          0x003cu

#define DISPC_OSD_CTRL          0x0040u
#define DISPC_OSD_BASE_ADDR     0x0044u
#define DISPC_OSD_SIZE_XY       0x0048u
#define DISPC_OSD_PITCH         0x004cu
#define DISPC_OSD_DISP_XY       0x0050u
#define DISPC_OSD_ALPHA         0x0054u
#define DISPC_OSD_CK            0x0058u

#define DISPC_INT_EN            0x0070u
#define DISPC_INT_CLR           0x0074u
#define DISPC_INT_STATUS        0x0078u
#define DISPC_INT_RAW           0x007cu

#define DISPC_DPI_CTRL          0x0080u
#define DISPC_DPI_H_TIMING      0x0084u
#define DISPC_DPI_V_TIMING      0x0088u
#define DISPC_DPI_STS0          0x008cu
#define DISPC_DPI_STS1          0x0090u

#define DISPC_DPI_CTRL_SW_UPD   (1u << 4)
#define DISPC_DPI_CTRL_UPD      (1u << 5)
#define DISPC_CTRL_EN           (1u << 0)
#define DISPC_CTRL_START        (1u << 4)
#define DISPC_CTRL_DITHER       (1u << 6)
#define DISPC_CTRL_PWR          (1u << 7)

/*
 * OSD layer for a 720x1280 32-bit 0xAARRGGBB buffer: OSD enable (bit 0),
 * block alpha (bit 2), data format 3 << 4 (32-bit ABGR).  Bit 15 (R/B
 * swap) is left clear: the bootloader's own OSD_CTRL=0x35 on this panel
 * is what makes 0xffRRGGBB render with the expected channel order.  With
 * bit 15 set, Run 2 showed red/blue swapped (cyan heartbeat looked
 * yellow, red/blue colour bars were exchanged).
 */
#define DISPC_OSD_CTRL_32BIT    0x00000035u

/* DSI clock/power bits used by sprdfb_chip_8830.c dsi_enable() */
#define DSI_REG_EB              REG_AP_AHB_AHB_EB
#define DSI_BIT_EB              BIT_DSI_EB

/* ------------------------------------------------------------------ */
/* Misc identification registers                                      */
/* ------------------------------------------------------------------ */
#define REG_AON_APB_AON_CHIP_ID0 REG_AON_APB_CHIP_ID
/* DTS timer interrupt numbers (hwirq = 28 for GPTIMER0 timer 0) */

#endif /* J3_SOC_H */
