/*
 * SPRD DISPC0 OSD takeover for the J3 (2016) 720x1280 Super AMOLED.
 *
 * The Samsung bootloader has already powered the S6E8AA5X01 panel, set up
 * the MIPI DSI video-mode timing and enabled DISPC scanout for its splash
 * screen.  The stock Linux driver explicitly supports this hand-off
 * ("dispc has already initialized" path in sprdfb_dispc_early_init() and
 * the panel_ready branch in sprdfb_dsi_init()), where it keeps the DSI
 * link and panel state and only reprograms the DISPC OSD window.
 *
 * This driver follows that path: no DISPC soft reset (that would clear
 * the DPI timing registers), re-enable the display clocks, point OSD
 * layer 0 at the reserved framebuffer and kick a register update.
 * Reference: drivers/video/sprdfb/sprdfb_dispc.c in the stock kernel.
 */
#include "dispc.h"
#include "clocks.h"
#include "timer.h"
#include "../soc.h"

#define DISPC_REG(off)          (DISPC_BASE + (off))

static void dispc_write(uint32_t off, uint32_t val)
{
    mmio_write32(DISPC_REG(off), val);
}

static uint32_t dispc_read(uint32_t off)
{
    return mmio_read32(DISPC_REG(off));
}

void dispc_capture(struct dispc_snapshot *s)
{
    s->ctrl         = dispc_read(DISPC_CTRL);
    s->size_xy      = dispc_read(DISPC_SIZE_XY);
    s->buf_thres    = dispc_read(DISPC_BUF_THRES);
    s->sts          = dispc_read(DISPC_STS);
    s->osd_ctrl     = dispc_read(DISPC_OSD_CTRL);
    s->osd_base     = dispc_read(DISPC_OSD_BASE_ADDR);
    s->osd_size_xy  = dispc_read(DISPC_OSD_SIZE_XY);
    s->osd_pitch    = dispc_read(DISPC_OSD_PITCH);
    s->osd_disp_xy  = dispc_read(DISPC_OSD_DISP_XY);
    s->osd_alpha    = dispc_read(DISPC_OSD_ALPHA);
    s->dpi_ctrl     = dispc_read(DISPC_DPI_CTRL);
    s->dpi_h_timing = dispc_read(DISPC_DPI_H_TIMING);
    s->dpi_v_timing = dispc_read(DISPC_DPI_V_TIMING);
    s->dpi_sts0     = dispc_read(DISPC_DPI_STS0);
    s->dpi_sts1     = dispc_read(DISPC_DPI_STS1);
    s->int_en       = dispc_read(DISPC_INT_EN);
    s->int_status   = dispc_read(DISPC_INT_STATUS);
    s->ahb_eb       = mmio_read32(REG_AP_AHB_AHB_EB);
    s->aon_eb1      = mmio_read32(REG_AON_APB_APB_EB1);
    s->dispc0_cfg   = mmio_read32(REG_AP_CLK_DISPC0_CFG);
    s->dbi_cfg      = mmio_read32(REG_AP_CLK_DISPC0_DBI_CFG);
    s->dpi_cfg      = mmio_read32(REG_AP_CLK_DISPC0_DPI_CFG);
}

void dispc_takeover(uint32_t fb_phys)
{
    clocks_display_enable();

    /* Background and buffer threshold from sprdfb_dispc_init(). */
    dispc_write(DISPC_BG_COLOR, 0x00000000u);
    dispc_write(DISPC_SIZE_XY, J3_FB_WIDTH | (J3_FB_HEIGHT << 16));
    dispc_write(DISPC_BUF_THRES, 0x1388u | (0x0000u << 14) | (0x1388u << 16));

    /* Hold OSD disabled while changing its window parameters. */
    dispc_write(DISPC_OSD_CTRL, 0);

    /* Program register updates to take effect on software update only. */
    reg_set(DISPC_REG(DISPC_DPI_CTRL), DISPC_DPI_CTRL_SW_UPD);

    dispc_write(DISPC_OSD_BASE_ADDR, fb_phys);
    dispc_write(DISPC_OSD_SIZE_XY, J3_FB_WIDTH | (J3_FB_HEIGHT << 16));
    dispc_write(DISPC_OSD_PITCH, J3_FB_WIDTH);
    dispc_write(DISPC_OSD_DISP_XY, 0);
    dispc_write(DISPC_OSD_ALPHA, 0xffu);
    dispc_write(DISPC_OSD_CK, 0x00000000u);
    dispc_write(DISPC_OSD_CTRL, DISPC_OSD_CTRL_32BIT);

    /* CTRL: dithering, power on, module enable, MSB expansion mode 0. */
    uint32_t ctrl = dispc_read(DISPC_CTRL);
    ctrl &= ~(0x3u << 16);
    ctrl |= DISPC_CTRL_EN | DISPC_CTRL_DITHER | DISPC_CTRL_PWR;
    dispc_write(DISPC_CTRL, ctrl);

    /* Clear any stale interrupt and disable DISPC IRQs (polling only). */
    dispc_write(DISPC_INT_EN, 0);
    dispc_write(DISPC_INT_CLR, 0x3fu);

    /* First-frame update sequence from sprdfb_dispc_init()/dispc_run(). */
    reg_set(DISPC_REG(DISPC_DPI_CTRL), DISPC_DPI_CTRL_UPD);
    timer_delay_us(30);
    reg_clr(DISPC_REG(DISPC_DPI_CTRL), DISPC_DPI_CTRL_SW_UPD);
    reg_set(DISPC_REG(DISPC_CTRL), DISPC_CTRL_START);
    dsb();
}
