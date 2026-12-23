/*
 * One triangle with a red, a green and a blue corner, as plain data for the geometry processor and
 * both pixel processors, which share the first picture of gpu_job.h.  No hardware access, so
 * tests/gpu_job_test.c can check it on the Mac.
 *
 * Shaders and command order are from Mesa lima's recording of a triangle in square3ang/m0xnu
 * (gpu/mali400/tri.dump), with sizes and addresses changed for a 128x128 picture.
 */
#ifndef J3_GPU_TRI_H
#define J3_GPU_TRI_H
#include "gpu_job.h"

#define GT_DATA    0x42000u         /* read only for the chip: shaders, corners, commands */
#define GT_VS      (GT_DATA + 0x000u)
#define GT_FS      (GT_DATA + 0x100u)
#define GT_POS     (GT_DATA + 0x200u)
#define GT_COL     (GT_DATA + 0x218u)
#define GT_ATTR    (GT_DATA + 0x240u)
#define GT_UNIF    (GT_DATA + 0x280u)
#define GT_VARY    (GT_DATA + 0x2c0u)
#define GT_RSW     (GT_DATA + 0x300u)
#define GT_VSCMD   (GT_DATA + 0x340u)
#define GT_PLBUCMD (GT_DATA + 0x3c0u)
#define GT_BLOCKS  (GT_DATA + 0x800u)
#define GT_STREAM(i) (GT_DATA + 0xa00u + 0x240u * (i))  /* tile list for each pixel processor */
#define GT_VERT    0x44000u         /* written by the chip: corners and colours */
#define GT_PLB     0x46000u         /* written by the chip: what is in each tile */
#define GT_PLB_LEN 0x8000u          /* 64 tiles of 512 bytes */
#define GT_HEAP    0x50000u         /* written by the chip: room for longer lists */
#define GT_HEAP_LEN 0x10000u
#define GT_END     (GT_HEAP + GT_HEAP_LEN)
_Static_assert(GJ_END < GT_DATA && GJ_BASE + GT_END + 0x1000u <= GJ_LIMIT, "work memory overlap");
_Static_assert(GJ_W == 128u && GJ_H == 128u, "sizes below are for 128x128");

#define GT_BACK    0xff331a1au      /* R 1a, G 1a, B 33 */

static inline void gt_put(volatile uint32_t *mem, uint32_t off, const uint32_t *w, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        mem[off / 4u + i] = w[i];
}

/* After gj_build, before the chip's page tables are switched on. */
static inline void gt_build(volatile uint32_t *mem)
{
    static const uint32_t vs[36] = {
        0xad4ad463u, 0x438002b5u, 0x0147ff80u, 0x000a8d30u, 0xad41da56u, 0x438002b5u, 0x0007ff80u, 0x000ad510u,
        0xad4ad6b5u, 0x038002b5u, 0x0007ff80u, 0x000ad500u, 0x668ad6b5u, 0x038082b5u, 0x003fff80u, 0x000ad500u,
        0x6c0ad6b5u, 0x038082b5u, 0x0037ff80u, 0x000ad500u, 0xb4080a01u, 0x43800ab5u, 0x0007ff80u, 0x000ad500u,
        0xb3074e00u, 0x43802acdu, 0x0247ff80u, 0x00084900u, 0x74c84a36u, 0x478062c0u, 0xc647d080u, 0x00008908u,
        0x64cb42d7u, 0x038041b2u, 0x40026400u, 0x000ad508u };
    static const uint32_t fs[7] = {
        0x000230a7u, 0x71003c60u, 0x00000904u, 0xc00c1f1cu, 0x07800f90u, 0u, 0u };
    /* (0, 0.8) (-0.8, -0.8) (0.8, -0.8), then red, green, blue */
    static const uint32_t corners[15] = {
        0u, 0x3f4ccccdu, 0xbf4ccccdu, 0xbf4ccccdu, 0x3f4ccccdu, 0xbf4ccccdu,
        0x3f800000u, 0u, 0u, 0u, 0x3f800000u, 0u, 0u, 0u, 0x3f800000u };
    static const uint32_t unif[10] = {  /* half width, half height, 0.5: scale, then offset; limits */
        0x42800000u, 0x42800000u, 0x3f000000u, 0u, 0x42800000u, 0x42800000u, 0x3f000000u, 0u,
        0xc7000000u, 0x47000000u };
    const uint32_t b = GJ_BASE;
    const uint32_t attr[4] = { b + GT_POS, 0x4001u, b + GT_COL, 0x6002u };
    const uint32_t vary[4] = { b + GT_VERT, 0x8020u, b + GT_VERT + 0x40u, 0x8002u };
    const uint32_t rsw[16] = {
        0u, 0u, 0xfc3b1ad2u, 0x3eu, 0xffff0000u, 0xff000007u, 0xff000007u, 0xffffu,
        0xf807u, (b + GT_FS) | 7u, 0u, 0u, 0u, 0x1202u, 0x2000u, b + GT_VERT + 0x40u };
    const uint32_t vscmd[24] = {
        0x00028000u, 0x50000000u, 0x00000001u, 0x50000000u, b + GT_UNIF, 0x30030000u, b + GT_VS, 0x40090000u,
        0x00702000u, 0x10000040u, 0x01000100u, 0x10000042u, 0x00000003u, 0x10000041u, b + GT_ATTR, 0x20040000u,
        b + GT_VARY, 0x20040008u, 0x03000000u, 0u, 0u, 0x60000000u, 0u, 0x50000000u };
    const uint32_t plbu[38] = {
        0x00000200u, 0x1000010bu, 0u, 0x1000010cu, 7u << 24 | 7u << 8, 0x10000109u, 8u, 0x30000000u,
        b + GT_BLOCKS, 0x28000000u | 63u, 0u, 0x10000107u, 0x43000000u, 0x10000108u, 0u, 0x10000105u,
        0x43000000u, 0x10000106u, 0x00010002u, 0x60000000u, 0x00002200u, 0x1000010bu,
        b + GT_RSW, 0x80000000u | (b + GT_VERT) >> 4, 127u << 15, 0x70000000u | 127u << 13, 0u, 0x1000010au,
        0u, 0x1000010eu, 0x3f800000u, 0x1000010fu, 0x03000000u, 0x00040000u, 0x00010001u, 0x60000000u,
        0u, 0x50000000u };
    uint32_t i, x, y, n[2] = { GT_STREAM(0) / 4u, GT_STREAM(1) / 4u };
    for (i = GT_DATA / 4u; i < GT_END / 4u; i++)
        mem[i] = 0;
    gj_map(mem, GT_DATA, 0x1000u, GJ_RO);
    gj_map(mem, GT_VERT, 0x1000u, GJ_RW);
    gj_map(mem, GT_PLB, GT_PLB_LEN, GJ_RW);
    gj_map(mem, GT_HEAP, GT_HEAP_LEN, GJ_RW);
    gt_put(mem, GT_VS, vs, 36u);
    gt_put(mem, GT_FS, fs, 7u);
    gt_put(mem, GT_POS, corners, 15u);
    gt_put(mem, GT_ATTR, attr, 4u);
    gt_put(mem, GT_UNIF, unif, 10u);
    gt_put(mem, GT_VARY, vary, 4u);
    gt_put(mem, GT_RSW, rsw, 16u);
    gt_put(mem, GT_VSCMD, vscmd, 24u);
    gt_put(mem, GT_PLBUCMD, plbu, 38u);
    for (y = 0; y < 8u; y++)
        for (x = 0; x < 8u; x++) {
            uint32_t plb = b + GT_PLB + (y * 8u + x) * 512u, *k = &n[(x + y) & 1u];
            mem[GT_BLOCKS / 4u + y * 8u + x] = plb;
            mem[(*k)++] = 0;
            mem[(*k)++] = 0xb8000000u | x | y << 8;
            mem[(*k)++] = 0xe0000002u | (plb >> 3 & ~0xe0000003u);
            mem[(*k)++] = 0xb0000000u;
        }
    for (i = 0; i < 2u; i++) {
        mem[n[i]] = 0;
        mem[n[i] + 1u] = 0xbc000000u;
    }
}

/* Geometry processor: command lists and heap, start and end of each. */
static inline void gt_gp(uint32_t r[6])
{
    r[0] = GJ_BASE + GT_VSCMD;
    r[1] = r[0] + 24u * 4u;
    r[2] = GJ_BASE + GT_PLBUCMD;
    r[3] = r[2] + 38u * 4u;
    r[4] = GJ_BASE + GT_HEAP;
    r[5] = r[4] + GT_HEAP_LEN;
}

/* What one pixel should be.  Row 0 is the bottom of the picture, as in OpenGL.  Returns 0 when the
 * pixel is too close to an edge to say. */
static inline int gt_want(uint32_t x, uint32_t y, uint32_t *rgb)
{
    int32_t px = (int32_t)(10u * x + 5u) - 128, py = (int32_t)(10u * y + 5u) - 128;
    int32_t r = 2 * py, b = 2 * px - py, g = 2048 - r - b, m = r < b ? r : b;
    if (g < m)
        m = g;
    if (m > -24 && m < 24)
        return 0;
    *rgb = m < 0 ? gj_pixel(GT_BACK) & 0xffffffu
                 : (uint32_t)(r * 255 / 2048) << 16 | (uint32_t)(g * 255 / 2048) << 8 | (uint32_t)(b * 255 / 2048);
    return 1;
}

/* 0 = right; 1 = a wrong pixel; 2 = wrote outside.  *at is the first wrong place, x | y << 16. */
static inline uint32_t gt_check(const volatile uint32_t *mem, uint32_t *at)
{
    uint32_t x, y, i, want = 0;
    for (i = 0; i < GJ_GUARD; i += 4u)
        if (mem[(GJ_OUT(0) - GJ_GUARD + i) / 4u] != GJ_CANARY ||
            mem[(GJ_OUT(0) + GJ_OUT_LEN + i) / 4u] != GJ_CANARY)
            return 2u;
    for (y = 0; y < GJ_H; y++)
        for (x = 0; x < GJ_W; x++) {
            uint32_t got = mem[GJ_OUT(0) / 4u + y * GJ_W + x];
            if (!gt_want(x, y, &want))
                continue;
            for (i = 0; i < 24u; i += 8u) {
                int32_t d = (int32_t)(got >> i & 255u) - (int32_t)(want >> i & 255u);
                if (d < -4 || d > 4 || got >> 24 != 255u) {
                    *at = x | y << 16;
                    return 1u;
                }
            }
        }
    return 0;
}
#endif
