/*
 * Mali-400 page table and "fill with one colour" job, as plain data.  No hardware access, so
 * tests/gpu_job_test.c can check it on the Mac.
 *
 * Frame and tile stream layout follow Mesa lima (MIT) and gpu/mali400/mali400.c in
 * square3ang/m0xnu (GPL-2.0, as marked in that file).
 *
 * The GPU sees only this block: 464 KiB between the end of XNU's memory and the framebuffer,
 * mapped uncached by the kernel entry code and used by nothing else.
 */
#ifndef J3_GPU_JOB_H
#define J3_GPU_JOB_H
#include <stdint.h>

#define GJ_BASE    0x9eb00000u
#define GJ_LIMIT   0x9eb74000u      /* the framebuffer starts here */
#define GJ_DTE     0x00000u         /* page directory */
#define GJ_PT      0x01000u         /* one page table: covers 0x9e800000-0x9ebfffff */
#define GJ_RSW     0x02000u
#define GJ_PROG    0x02040u
#define GJ_STREAM  0x03000u
#define GJ_OUT(i)  (0x10000u + 0x20000u * (i))  /* one picture for each pixel processor */
#define GJ_W       128u
#define GJ_H       128u
#define GJ_STRIDE  (GJ_W * 4u)
#define GJ_OUT_LEN (GJ_STRIDE * GJ_H)
#define GJ_GUARD   0x1000u          /* checked, and not mapped for the GPU, on both sides */
#define GJ_END     (GJ_OUT(1) + GJ_OUT_LEN + GJ_GUARD)
#define GJ_FRAME   23u
#define GJ_WB      12u
#define GJ_RO      0x18bu           /* present, readable, cached for reading */
#define GJ_RW      0x18fu           /* the same, and writable */

_Static_assert(GJ_BASE + GJ_END <= GJ_LIMIT, "would reach the framebuffer");
_Static_assert(GJ_OUT(0) + GJ_OUT_LEN + GJ_GUARD <= GJ_OUT(1) - GJ_GUARD, "pictures overlap");

static inline void gj_map(volatile uint32_t *mem, uint32_t off, uint32_t len, uint32_t flags)
{
    uint32_t p;
    for (p = off & ~0xfffu; p < off + len; p += 0x1000u)
        mem[(GJ_PT + (((GJ_BASE + p) >> 12 & 0x3ffu) * 4u)) / 4u] = (GJ_BASE + p) | flags;
}

/* Page tables, the small fill program and the tile list. */
static inline void gj_build(volatile uint32_t *mem)
{
    static const uint32_t prog[8] = {   /* Mesa's PP_CLEAR_PROGRAM */
        0x00020425u, 0x0000000cu, 0x01e007cfu, 0xb0000000u, 0x000005f5u, 0u, 0u, 0u };
    volatile uint32_t *s = mem + GJ_STREAM / 4u;
    uint32_t i, x, y;
    for (i = 0; i < GJ_OUT(0) / 4u; i++)
        mem[i] = 0;
    mem[GJ_DTE / 4u + (GJ_BASE >> 22)] = (GJ_BASE + GJ_PT) | 1u;
    gj_map(mem, GJ_RSW, 0x2000u, GJ_RO);    /* program and tile list */
    for (i = 0; i < 2u; i++)
        gj_map(mem, GJ_OUT(i), GJ_OUT_LEN, GJ_RW);
    mem[GJ_RSW / 4u + 8u] = 0x0000f008u;
    mem[GJ_RSW / 4u + 9u] = GJ_BASE + GJ_PROG;
    mem[GJ_RSW / 4u + 13u] = 0x00000100u;
    for (i = 0; i < 8u; i++)
        mem[GJ_PROG / 4u + i] = prog[i];
    for (y = 0; y < (GJ_H + 15u) / 16u; y++)
        for (x = 0; x < (GJ_W + 15u) / 16u; x++) {
            *s++ = 0;
            *s++ = 0xb8000000u | x | y << 8;
        }
    *s++ = 0;
    *s++ = 0xbc000000u;
}

/* Register values for one job.  rgba is R | G << 8 | B << 16 | A << 24. */
static inline void gj_frame(uint32_t f[GJ_FRAME], uint32_t wb[GJ_WB], uint32_t out, uint32_t rgba)
{
    uint32_t i;
    for (i = 0; i < GJ_FRAME; i++)
        f[i] = 0;
    for (i = 0; i < GJ_WB; i++)
        wb[i] = 0;
    f[0] = GJ_BASE + GJ_STREAM;
    f[1] = GJ_BASE + GJ_RSW;
    f[3] = 2u;                      /* early depth test */
    f[4] = 0xffffffu;               /* depth clear value */
    f[6] = f[7] = f[8] = f[9] = rgba;
    f[10] = GJ_W - 1u;
    f[11] = GJ_H - 1u;
    f[16] = 1u;
    f[17] = GJ_H * 2u - 1u;
    f[18] = 0x77u;
    f[19] = 1u;
    f[21] = 1u << 2 | 1u << 3 | 1u << 9 | 1u << 10 | 1u << 11;
    f[22] = 0x8888u;
    wb[0] = 2u;                     /* colour buffer */
    wb[1] = GJ_BASE + GJ_OUT(out);
    wb[2] = 3u;                     /* B8G8R8A8, the screen's format */
    wb[5] = GJ_STRIDE / 8u;
}

/* What the CPU should read back for that colour. */
static inline uint32_t gj_pixel(uint32_t rgba)
{
    return (rgba & 0xff00ff00u) | (rgba & 0xffu) << 16 | (rgba >> 16 & 0xffu);
}

#define GJ_CANARY 0x5aa5c33cu
static inline void gj_paint(volatile uint32_t *mem, uint32_t out)
{
    uint32_t i;
    for (i = GJ_OUT(out) - GJ_GUARD; i < GJ_OUT(out) + GJ_OUT_LEN + GJ_GUARD; i += 4u)
        mem[i / 4u] = GJ_CANARY;
}

/* 0 = every pixel right and nothing written outside; 1 = wrong pixel; 2 = guard overwritten. */
static inline uint32_t gj_check(const volatile uint32_t *mem, uint32_t out, uint32_t want)
{
    uint32_t i;
    for (i = 0; i < GJ_GUARD; i += 4u)
        if (mem[(GJ_OUT(out) - GJ_GUARD + i) / 4u] != GJ_CANARY ||
            mem[(GJ_OUT(out) + GJ_OUT_LEN + i) / 4u] != GJ_CANARY)
            return 2u;
    for (i = 0; i < GJ_OUT_LEN; i += 4u)
        if (mem[(GJ_OUT(out) + i) / 4u] != want)
            return 1u;
    return 0;
}
#endif
