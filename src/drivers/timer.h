#ifndef J3_DRV_TIMER_H
#define J3_DRV_TIMER_H

#include <stdint.h>

void timer_init(void);
void timer_irq_handler(void);

uint32_t timer_irq_count(void);
uint32_t timer_raw(void);
uint64_t timer_us(void);
void timer_delay_us(uint32_t us);
void timer_delay_ms(uint32_t ms);

#endif /* J3_DRV_TIMER_H */
