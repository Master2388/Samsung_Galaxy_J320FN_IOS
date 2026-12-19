#ifndef J3_DRV_EMMC_H
#define J3_DRV_EMMC_H

#include <stdint.h>

/*
 * Minimal polled driver for the SM-J320FN internal eMMC on the SPRD
 * sdhost-3.0 controller (0x20600000), written from the stock Linux driver
 * drivers/mmc/host/sdhost.c + sdhost.h.  No microSD support.
 */
int emmc_init(void);
int emmc_read_block(uint32_t lba, void *dst512);
int emmc_read_blocks(uint32_t lba, uint32_t count, void *dst);
int emmc_write_block(uint32_t lba, const void *src512);
uint32_t emmc_sector_count(void);
void emmc_demo(void);

#endif /* J3_DRV_EMMC_H */
