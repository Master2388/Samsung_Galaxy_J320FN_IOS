#ifndef J3_DRV_WATCHDOG_H
#define J3_DRV_WATCHDOG_H

#include <stdint.h>

void watchdog_set_margins(uint32_t chip_s, uint32_t ap_s,
                          uint32_t ca7_s, uint32_t ca7_irq_s);
void watchdog_init(void);
void watchdog_feed(void);

#endif /* J3_DRV_WATCHDOG_H */
