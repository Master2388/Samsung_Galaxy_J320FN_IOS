#ifndef J3_DRV_WATCHDOG_H
#define J3_DRV_WATCHDOG_H

#include <stdint.h>

void watchdog_init(void);
void watchdog_feed(void);

#endif /* J3_DRV_WATCHDOG_H */
