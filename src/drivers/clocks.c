/*
 * Minimal SC9830 clock-gate setup for the bring-up payload.
 *
 * The display mux/divider values mirror what the stock kernel's
 * sprdfb_dispc.c requests through the CCF clock tree described in
 * arch/arm/boot/dts/scx35l-sp9830ied-clocks.dtsi:
 *
 *   clk_dispc0      parent clk_256m (index 2), /1          -> 256 MHz
 *   clk_dispc0_dbi  parent clk_256m (index 3), /1          -> 256 MHz
 *   clk_dispc0_dpi  parent clk_384m (index 3), /5          -> 76.8 MHz
 *                   (720+130+90+40)x(1280+14+6+4)x60 = 76.6752 MHz)
 *
 * Register fields (DTS clock nodes):
 *   0x2150002c: [1:0] mux, [10:8] divider (value = div - 1)
 *   0x21500030: [1:0] mux, [10:8] divider
 *   0x21500034: [1:0] mux, [15:8] divider (value = div - 1)
 * Enable gates: AHB_EB bit1 (DISPC0), AON_APB_EB1 bit11 (DISP_EMC),
 * AP_APB_EB bit18 (AP_CKG).
 */
#include "clocks.h"
#include "../soc.h"

void clocks_init(void)
{
    /* Always-on timer/systimer gates, ADI and watchdog gates. */
    reg_set(REG_AON_APB_APB_EB0,
            BIT_AON_TMR_EB | BIT_AP_SYST_EB | BIT_AP_TMR0_EB |
            BIT_ADI_EB | BIT_AP_WDG_EB);
    reg_set(REG_AON_APB_APB_EB1,
            BIT_AP_TMR1_EB | BIT_AP_TMR2_EB | BIT_CA7_WDG_EB);
    reg_set(REG_AON_APB_APB_RTC_EB, BIT_AP_WDG_RTC_EB | BIT_CA7_WDG_RTC_EB);
    dsb();
}

void clocks_display_enable(void)
{
    reg_set(REG_AP_APB_APB_EB, BIT_AP_CKG_EB);
    reg_set(REG_AON_APB_APB_EB1, BIT_DISP_EMC_EB);
    reg_set(REG_AP_AHB_AHB_EB, BIT_DISPC0_EB | BIT_DSI_EB);
    reg_set(REG_AP_AHB_MISC_CKG_EN, BIT_DPHY_CFG_CKG_EN | BIT_DPHY_REF_CKG_EN);

    /* Muxes and dividers for the three DISPC clocks. */
    reg_rmw(REG_AP_CLK_DISPC0_CFG, 0x00000703u, (2u << 0) | (0u << 8));
    reg_rmw(REG_AP_CLK_DISPC0_DBI_CFG, 0x00000703u, (3u << 0) | (0u << 8));
    reg_rmw(REG_AP_CLK_DISPC0_DPI_CFG, 0x0000ff03u, (3u << 0) | (4u << 8));
    dsb();
}
