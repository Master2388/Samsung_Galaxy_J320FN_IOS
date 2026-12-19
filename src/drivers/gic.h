#ifndef J3_DRV_GIC_H
#define J3_DRV_GIC_H

#include <stdint.h>

void gic_init(void);
void gic_enable_irq(uint32_t id);
uint32_t gic_ack(void);
void gic_eoi(uint32_t iar);

uint32_t gic_read_typer(void);
uint32_t gic_read_dist_ctlr(void);
uint32_t gic_read_cpu_ctlr(void);
uint32_t gic_irq_group(uint32_t id);

#endif /* J3_DRV_GIC_H */
