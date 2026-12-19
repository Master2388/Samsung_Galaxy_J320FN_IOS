#ifndef J3_DRV_DISPC_H
#define J3_DRV_DISPC_H

#include <stdint.h>

struct dispc_snapshot {
    uint32_t ctrl;
    uint32_t size_xy;
    uint32_t buf_thres;
    uint32_t sts;
    uint32_t osd_ctrl;
    uint32_t osd_base;
    uint32_t osd_size_xy;
    uint32_t osd_pitch;
    uint32_t osd_disp_xy;
    uint32_t osd_alpha;
    uint32_t dpi_ctrl;
    uint32_t dpi_h_timing;
    uint32_t dpi_v_timing;
    uint32_t dpi_sts0;
    uint32_t dpi_sts1;
    uint32_t int_en;
    uint32_t int_status;
    uint32_t ahb_eb;
    uint32_t aon_eb1;
    uint32_t dispc0_cfg;
    uint32_t dbi_cfg;
    uint32_t dpi_cfg;
};

void dispc_capture(struct dispc_snapshot *s);
void dispc_takeover(uint32_t fb_phys);

#endif /* J3_DRV_DISPC_H */
