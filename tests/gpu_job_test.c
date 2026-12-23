/* Host test for the first GPU drawing job (tools/xnushim_j3/gpu_job.h).  Walks the page tables the way
 * the chip does, to prove that it can reach only its own program and pictures. */
#include "../tools/xnushim_j3/gpu_tri.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static uint32_t *mem;
static uint32_t walk(uint32_t va)
{
    uint32_t d = mem[GJ_DTE / 4 + (va >> 22)];
    if (!(d & 1)) return 0;
    if ((d & ~0xfffu) != GJ_BASE + GJ_PT) return ~0u;
    return mem[GJ_PT / 4 + (va >> 12 & 0x3ff)];
}
int main(void)
{
    uint32_t f[GJ_FRAME], wb[GJ_WB], i, writable = 0, readable = 0, tiles = 0;
    uint64_t va;
    mem = malloc(GJ_LIMIT - GJ_BASE);
    for (i = 0; i < (GJ_LIMIT - GJ_BASE) / 4; i++) mem[i] = 0xdeadbeef;
    gj_build(mem);
    gj_paint(mem, 0); gj_paint(mem, 1);
    CHECK(mem[GJ_END / 4] == 0xdeadbeef);               /* nothing written past the block */
    for (va = 0; va < 1ull << 32; va += 0x1000) {
        uint32_t e = walk((uint32_t)va), off = (uint32_t)va - GJ_BASE;
        if (!e) continue;
        CHECK((e & ~0xfffu) == (uint32_t)va);
        if (e & 4) {
            CHECK((off >= GJ_OUT(0) && off < GJ_OUT(0) + GJ_OUT_LEN) ||
                  (off >= GJ_OUT(1) && off < GJ_OUT(1) + GJ_OUT_LEN));
            writable++;
        } else {
            CHECK(off >= GJ_RSW && off < GJ_STREAM + 0x1000);
            readable++;
        }
    }
    CHECK(writable == 2 * GJ_OUT_LEN / 0x1000 && readable == 2);
    for (i = GJ_STREAM / 4; mem[i + 1] != 0xbc000000u; i += 2, tiles++)
        CHECK(!mem[i] && mem[i + 1] == (0xb8000000u | tiles % 8 | tiles / 8 << 8));
    CHECK(tiles == 64 && i * 4 + 8 <= GJ_STREAM + 0x1000);
    gj_frame(f, wb, 1, 0xff332211u);
    CHECK(wb[1] == GJ_BASE + GJ_OUT(1) && wb[5] == 64 && f[10] == 127 && f[17] == 255 && f[9] == 0xff332211u);
    CHECK(gj_pixel(0xff332211u) == 0xff112233u);
    CHECK(gj_check(mem, 0, 1) == 1);                    /* not drawn yet */
    for (i = 0; i < GJ_OUT_LEN; i += 4) mem[(GJ_OUT(0) + i) / 4] = 0xff112233u;
    CHECK(gj_check(mem, 0, 0xff112233u) == 0);
    mem[(GJ_OUT(0) + GJ_OUT_LEN) / 4] = 0;
    CHECK(gj_check(mem, 0, 0xff112233u) == 2);
    {   /* the triangle: same limits, with its own four areas added */
        uint32_t r[6], at = 0, n, x, y, seen[64] = {0}, want, in = 0, skip = 0;
        writable = readable = 0;
        for (i = 0; i < (GJ_LIMIT - GJ_BASE) / 4; i++) mem[i] = 0xdeadbeef;
        gj_build(mem); gt_build(mem); gj_paint(mem, 0); gj_paint(mem, 1);
        CHECK(mem[GT_END / 4] == 0xdeadbeef && mem[GJ_END / 4] == 0xdeadbeef);
        for (va = 0; va < 1ull << 32; va += 0x1000) {
            uint32_t e = walk((uint32_t)va), off = (uint32_t)va - GJ_BASE;
            if (!e) continue;
            CHECK((e & ~0xfffu) == (uint32_t)va && off < GT_END);
            if (e & 4) {
                CHECK((off >= GJ_OUT(0) && off < GJ_OUT(0) + GJ_OUT_LEN) ||
                      (off >= GJ_OUT(1) && off < GJ_OUT(1) + GJ_OUT_LEN) || off == GT_VERT ||
                      (off >= GT_PLB && off < GT_PLB + GT_PLB_LEN) || (off >= GT_HEAP && off < GT_END));
                writable++;
            } else {
                CHECK(off == GT_DATA || (off >= GJ_RSW && off < GJ_STREAM + 0x1000));
                readable++;
            }
        }
        CHECK(writable == 2 * 16 + 1 + 8 + 16 && readable == 3);
        gt_gp(r);
        CHECK(mem[(r[1] - GJ_BASE) / 4 - 1] == 0x50000000 && mem[(r[3] - GJ_BASE) / 4 - 1] == 0x50000000);
        CHECK(r[3] <= GJ_BASE + GT_BLOCKS && r[1] <= r[2] && r[5] - r[4] == GT_HEAP_LEN);
        CHECK(!(GT_VERT & 15) && !((GJ_BASE + GT_FS) & 63) && !((GJ_BASE + GT_RSW) & 63));
        for (n = 0; n < 2; n++) {       /* every tile exactly once, with its own list */
            const uint32_t *w = mem + GT_STREAM(n) / 4;
            CHECK(!((GJ_BASE + GT_STREAM(n)) & 31));
            for (tiles = 0; w[1] != 0xbc000000u; w += 4, tiles++) {
                CHECK(!w[0] && w[3] == 0xb0000000u && (w[1] & 0xffff0000u) == 0xb8000000u);
                x = w[1] & 255; y = w[1] >> 8 & 255;
                CHECK(x < 8 && y < 8 && !seen[y * 8 + x]++);
                CHECK((w[2] & 0x1ffffffcu) << 3 == GJ_BASE + GT_PLB + (y * 8 + x) * 512);
                CHECK(mem[GT_BLOCKS / 4 + y * 8 + x] == GJ_BASE + GT_PLB + (y * 8 + x) * 512);
            }
            CHECK(tiles == 32);
        }
        CHECK(GT_STREAM(1) + 0x240 <= GT_DATA + 0x1000);
        CHECK(gt_check(mem, &at) == 1 && at == 0);      /* nothing drawn yet */
        for (y = 0; y < GJ_H; y++)
            for (x = 0; x < GJ_W; x++) {
                if (!gt_want(x, y, &want)) { want = 0x123456; skip++; }
                else if (want != 0x1a1a33) in++;
                mem[GJ_OUT(0) / 4 + y * GJ_W + x] = 0xff000000u | want;
            }
        CHECK(in > 4600 && in < 5243 && skip < 900);    /* area is 102.4 * 102.4 / 2 = 5243 */
        CHECK(gt_want(64, 47, &want) && want >> 16 > 80 && want >> 16 < 90 && (want & 255) > 80 && (want & 255) < 90);
        CHECK(gt_want(64, 108, &want) && want >> 16 > 230);     /* red at the top */
        CHECK(gt_want(18, 15, &want) && (want >> 8 & 255) > 220 && gt_want(110, 15, &want) && (want & 255) > 220);
        CHECK(gt_check(mem, &at) == 0);
        mem[GJ_OUT(0) / 4 + 47 * GJ_W + 64] ^= 0x100000;
        CHECK(gt_check(mem, &at) == 1 && at == (64 | 47 << 16));
        mem[(GJ_OUT(0) - 4) / 4] = 0;
        CHECK(gt_check(mem, &at) == 2);
    }
    puts("gpu job OK");
    return 0;
}
