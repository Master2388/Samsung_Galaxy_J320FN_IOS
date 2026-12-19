#ifndef J3_CPU_H
#define J3_CPU_H

#include <stdint.h>

void cpu_install_vectors(void *table);
void cpu_mmu_init(void);
void cpu_mmu_init_icache_only(void);
void cpu_disable_caches(void);

uint32_t cpu_midr(void);
uint32_t cpu_mpidr(void);
uint32_t cpu_sctlr(void);
uint32_t cpu_ttbr0(void);
uint32_t cpu_dfsr(void);
uint32_t cpu_dfar(void);
uint32_t cpu_ifar(void);
uint32_t cpu_ifsr(void);
uint32_t cpu_adfsr(void);

static inline uint32_t cpu_read_cpsr(void)
{
    uint32_t v;
    __asm__ volatile("mrs %0, cpsr" : "=r"(v));
    return v;
}

static inline void cpu_irq_enable(void)
{
    __asm__ volatile("cpsie i" ::: "memory");
}

static inline void cpu_irq_disable(void)
{
    __asm__ volatile("cpsid i" ::: "memory");
}

#endif /* J3_CPU_H */
