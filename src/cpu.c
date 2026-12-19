/*
 * Cortex-A7 CPU support: identity-mapped 1 MiB sections, caches, and
 * CP15 diagnostic reads used by the on-screen crash reporter.
 */
#include "cpu.h"
#include "soc.h"

/*
 * 4096 first-level section descriptors = 16 KiB, 16 KiB aligned
 * (TTBR0 requires bits [13:0] = 0).
 *
 * Attributes (ARMv7-A short descriptor, section):
 *   0x00c16: bits[1:0]=0b10 section, B=1,C=0,TEX=0,XN=1,AP=0b11
 *            -> Shareable Device (peripherals)
 *   0x00c0e: bits[1:0]=0b10 section, B=1,C=1,TEX=0,XN=0,AP=0b11
 *            -> Normal WBWA cacheable, executable
 *   0x01c02: bits[1:0]=0b10 section, TEX=1,C=0,B=0,XN=0,AP=0b11
 *            -> Normal non-cacheable (DMA/FB)
 */
#define ATTR_DEVICE             0x00000c16u
#define ATTR_NORMAL_CACHED      0x00000c0eu
#define ATTR_NORMAL_NOCACHE     0x00001c02u

static uint32_t l1_table[4096] __attribute__((aligned(16384)));

void cpu_install_vectors(void *table)
{
    __asm__ volatile("mcr p15, 0, %0, c12, c0, 0" :: "r"(table) : "memory");
    dsb();
    isb();
}

void cpu_disable_caches(void)
{
    uint32_t sctlr;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr &= ~((1u << 0) | (1u << 2) | (1u << 12)); /* M, C, I off */
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(sctlr) : "memory");
    dsb();
    isb();
}

static void cpu_mmu_build_tables(void)
{
    for (uint32_t i = 0; i < 4096u; i++) {
        uint32_t pa = i << 20;
        uint32_t attr;
        if (i == 0xfffu) {
            /* High vectors: section 0xFFF00000 maps to physical
             * 0x80000000..0x800FFFFF, so virtual 0xFFFF0000 lands on
             * physical 0x800F0000 where start.S copied the vector block. */
            l1_table[i] = 0x80000000u | ATTR_NORMAL_CACHED;
            continue;
        }
        if (pa < 0x80000000u) {
            /* All peripheral windows (UART, GIC, timers, DISPC, DSI, ...) */
            attr = ATTR_DEVICE;
        } else if (pa >= 0x9c000000u && pa < 0xa0000000u) {
            /* Framebuffer (0x9eb74000) and ION: DMA-readable, skip caches */
            attr = ATTR_NORMAL_NOCACHE;
        } else if (pa >= 0x80000000u && pa < 0xe0000000u) {
            /* Normal DRAM (includes SMEM, modem carveouts, our image) */
            attr = ATTR_NORMAL_CACHED;
        } else {
            attr = ATTR_DEVICE;
        }
        l1_table[i] = (pa & 0xfff00000u) | attr;
    }
    dsb();

    /* TTBCR = 0: TTBR0 covers the full 4 GiB address space. */
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 2" :: "r"(0u) : "memory");
    /* TTBR0 = l1_table */
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 0" :: "r"((uint32_t)(uintptr_t)l1_table) : "memory");
    /* DACR = 0x00000001: domain 0 is client. */
    __asm__ volatile("mcr p15, 0, %0, c3, c0, 0" :: "r"(1u) : "memory");

    /* TLBIALL, BPIALL, ICIALLU */
    __asm__ volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(0u) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 6" :: "r"(0u) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 0" :: "r"(0u) : "memory");
    dsb();
    isb();
}

void cpu_mmu_init(void)
{
    cpu_mmu_build_tables();

    /* Enable MMU, D-cache and I-cache (SCTLR.M | C | I) and high vectors
     * (SCTLR.V), with VBAR pointing at the alias as well. */
    uint32_t sctlr;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr &= ~(1u << 1); /* A: disable strict alignment faults */
    sctlr |= (1u << 0) | (1u << 2) | (1u << 12) | (1u << 13);
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(sctlr) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c12, c0, 0" :: "r"(0xffff0000u) : "memory");
    dsb();
    isb();
}

/* Identity MMU map with only the instruction cache enabled (SCTLR.M | I).
 * Used by the XNU loader: speeds up the tinf decode loop dramatically while
 * keeping all data writes uncached, so there is no D-cache to clean before
 * handing over to XNU. */
void cpu_mmu_init_icache_only(void)
{
    cpu_mmu_build_tables();

    uint32_t sctlr;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr &= ~((1u << 1) | (1u << 2)); /* A off, D-cache off */
    sctlr |= (1u << 0) | (1u << 12) | (1u << 13); /* M | I | V */
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(sctlr) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c12, c0, 0" :: "r"(0xffff0000u) : "memory");
    dsb();
    isb();
}

uint32_t cpu_midr(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(v));
    return v;
}

uint32_t cpu_mpidr(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(v));
    return v;
}

uint32_t cpu_sctlr(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v));
    return v;
}

uint32_t cpu_ttbr0(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(v));
    return v;
}

uint32_t cpu_dfsr(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(v));
    return v;
}

uint32_t cpu_dfar(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(v));
    return v;
}

uint32_t cpu_ifar(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c6, c0, 2" : "=r"(v));
    return v;
}

uint32_t cpu_ifsr(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 1" : "=r"(v));
    return v;
}

uint32_t cpu_adfsr(void)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c5, c1, 0" : "=r"(v));
    return v;
}
