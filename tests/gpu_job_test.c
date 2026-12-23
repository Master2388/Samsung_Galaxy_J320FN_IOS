/* Host test for the first GPU drawing job (tools/xnushim_j3/gpu_job.h).  Walks the page tables the way
 * the chip does, to prove that it can reach only its own program and pictures. */
#include "../tools/xnushim_j3/gpu_job.h"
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
    puts("gpu job OK");
    return 0;
}
