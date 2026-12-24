/* Host test for the checks in tools/xnushim_j3/mali.c. */
#define J3_HOST_TEST
#include "../tools/xnushim_j3/mali.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t *t;
static uint32_t walk(uint32_t va)
{
    uint32_t d = t[va >> 22];
    if (!(d & 1)) return 0;
    assert((d & ~0xfffu) > WORK_PA && (d & ~0xfffu) < WORK_PA + WORK_LEN);
    return t[((d & ~0xfffu) - WORK_PA) / 4 + (va >> 12 & 0x3ff)];
}
int main(void)
{
    uint32_t used = 0, s, n = 0, b = POOL_PA + APP_POOL;
    struct pp_submit p = {0};
    uint64_t va;
    {   /* an app's geometry job stays in its own memory */
        uint32_t B = POOL_VA + 2u * APP_POOL, ok[6] = { B, B + 64u, B + 64u, B + 128u, B + 4096u, B + APP_POOL };
        uint32_t i, bad[6];
        assert(j3_mali_gp_ok(ok, B, APP_POOL));
        for (i = 0; i < 6u; i++) {
            __builtin_memcpy(bad, ok, sizeof(bad)); bad[i] = i & 1u ? B + APP_POOL + 4u : B - 4u;
            assert(!j3_mali_gp_ok(bad, B, APP_POOL));
            __builtin_memcpy(bad, ok, sizeof(bad)); bad[i] = i & 1u ? POOL_VA : 0xfffffff0u;
            assert(!j3_mali_gp_ok(bad, B, APP_POOL));
        }
        __builtin_memcpy(bad, ok, sizeof(bad)); bad[0] = bad[1] = 0;     /* no vertex commands */
        assert(j3_mali_gp_ok(bad, B, APP_POOL));
    }
    t = calloc(1, WORK_LEN);
    for (s = 0; s < CLIENTS; s++)
        assert(!j3_mali_map(t, WORK_PA, &used, POOL_VA + s * APP_POOL, POOL_PA + s * APP_POOL, APP_POOL));
    assert(used == POOL_LEN >> 22 && used <= PT_NUM);
    for (va = 0; va < 1ull << 32; va += 0x1000) {       /* the chip reaches the pool and nothing else */
        uint32_t e = walk((uint32_t)va);
        if (!e) continue;
        assert((e & ~0xfffu) == POOL_PA + ((uint32_t)va - POOL_VA) && (e & 0xfff) == PAGE_FLAGS);
        assert((e & ~0xfffu) >= POOL_PA && (e & ~0xfffu) < POOL_PA + POOL_LEN);
        n++;
    }
    assert(n == POOL_LEN >> 12);
    {   /* shared pictures: every place has its table, starts blank, is never writable and leaves the pool alone */
        uint32_t *u = calloc(1, WORK_LEN), *keep = t, m = 0, us = 0, k;
        t = u;
        assert(!j3_mali_map(t, WORK_PA, &us, POOL_VA, POOL_PA, POOL_LEN));
        assert(!j3_mali_share_init(t, WORK_PA, &us) && us == (POOL_LEN >> 22) + SHARES && us <= PT_NUM);
        for (k = 0; k < SHARE_LEN; k += 0x1000u)
            assert(!j3_mali_share_page(t, WORK_PA, 3u, k, 0x90000000u + k, PAGE_READ));
        assert(j3_mali_share_page(t, WORK_PA, SHARES, 0, BLANK_PA, PAGE_READ) && j3_mali_share_page(t, WORK_PA, 0, SHARE_LEN, BLANK_PA, PAGE_READ));
        assert(j3_mali_share_page(t, WORK_PA, 0, 4u, BLANK_PA, PAGE_READ) && j3_mali_share_page(t, WORK_PA, 0, 0, 0x90000004u, PAGE_READ));
        for (va = 0; va < 1ull << 32; va += 0x1000) {
            uint32_t e = walk((uint32_t)va), at = (uint32_t)va - SHARE_VA;
            if (!e || ((uint32_t)va >= POOL_VA && (uint32_t)va - POOL_VA < POOL_LEN)) {
                assert(!e || e == (POOL_PA + ((uint32_t)va - POOL_VA) | PAGE_FLAGS));
                continue;
            }
            assert(at < SHARES * SHARE_LEN && !(e & 4u));
            assert(e == ((at / SHARE_LEN == 3u ? 0x90000000u + at % SHARE_LEN : BLANK_PA) | PAGE_READ));
            m++;
        }
        assert(m == SHARES * SHARE_LEN >> 12);
        t = keep; free(u);
    }
    s = used;                                           /* mapping again takes no new tables */
    assert(!j3_mali_map(t, WORK_PA, &used, POOL_VA, POOL_PA, APP_POOL) && used == s);
    assert(j3_mali_map(t, WORK_PA, &used, 0x1001, POOL_PA, 0x1000) && j3_mali_map(t, WORK_PA, &used, 0, POOL_PA, 0));
    assert(j3_mali_map(t, WORK_PA, &used, 0xfffff000u, POOL_PA, 0x2000));
    used = PT_NUM;
    assert(j3_mali_map(t, WORK_PA, &used, 0xc0000000u, POOL_PA, 0x1000) && used == PT_NUM);
    /* memory of one program only */
    assert(j3_mali_range_ok(b, APP_POOL, b, APP_POOL) && j3_mali_range_ok(b + 0x1000, 0x1000, b, APP_POOL));
    assert(!j3_mali_range_ok(b - 0x1000, 0x1000, b, APP_POOL) && !j3_mali_range_ok(b, APP_POOL + 0x1000, b, APP_POOL));
    assert(!j3_mali_range_ok(b + APP_POOL, 0x1000, b, APP_POOL) && !j3_mali_range_ok(b + 0x1000, 0xfffff000u, b, APP_POOL));
    assert(!j3_mali_range_ok(b, 0, b, APP_POOL) && !j3_mali_range_ok(b + 4, 0x1000, b, APP_POOL));
    /* jobs */
    b = POOL_VA + APP_POOL;
    assert(!j3_mali_job_ok(&p, b, APP_POOL, 0));
    p.num_pp = 2; p.plbu[0] = b; p.plbu[1] = b + 0x100; p.wb[0] = 2; p.wb[1] = b + 0x1000;
    assert(j3_mali_job_ok(&p, b, APP_POOL, 0));
    p.num_pp = 4; assert(!j3_mali_job_ok(&p, b, APP_POOL, 0)); p.num_pp = 2;
    p.wb[1] = b - 0x1000; assert(!j3_mali_job_ok(&p, b, APP_POOL, 0)); p.wb[1] = b;
    p.wb[12] = 1; p.wb[13] = b + APP_POOL; assert(!j3_mali_job_ok(&p, b, APP_POOL, 0)); p.wb[13] = b;
    p.plbu[1] = 0; assert(!j3_mali_job_ok(&p, b, APP_POOL, 0));
    {   /* an app's finished picture, 720 x 1280: not one line outside its own place */
        struct pp_submit q = {0};
        uint32_t lo = SHARE_VA + 25u * SHARE_LEN, len = 0x384000u, k;
        q.num_pp = 2; q.plbu[0] = q.plbu[1] = b; q.frame[10] = 719; q.frame[11] = 1279;
        q.wb[0] = 2; q.wb[1] = lo; q.wb[2] = 3; q.wb[5] = 360;
        assert(j3_mali_out_in(&q, 0, lo, len) && !j3_mali_job_ok(&q, b, APP_POOL, 0) && j3_mali_job_ok(&q, b, APP_POOL, 1));
        assert(!j3_mali_job_ok(&q, b, APP_POOL, 2));
        static const uint32_t bad[][2] = { {0, 1}, {0, 0}, {1, SHARE_VA}, {1, 0}, {2, 2}, {3, 1}, {4, 2}, {5, 361}, {5, 100}, {5, 0xffffffffu}, {7, 3}, {8, 1} };
        for (k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
            struct pp_submit z = q;
            z.wb[bad[k][0]] = bad[k][1];
            assert(!j3_mali_out_in(&z, 0, lo, len));
        }
        q.wb[1] = lo + 2880u; assert(!j3_mali_out_in(&q, 0, lo, len)); q.wb[1] = lo + len; assert(!j3_mali_out_in(&q, 0, lo, len));
        q.wb[1] = lo; q.frame[11] = 1280; assert(!j3_mali_out_in(&q, 0, lo, len)); q.frame[11] = 0xffffffffu; assert(!j3_mali_out_in(&q, 0, lo, len));
        q.frame[11] = 1279; q.frame[10] = 720; assert(!j3_mali_out_in(&q, 0, lo, len));
        q.frame[10] = 719; q.frame[11] = 279;           /* 280 lines: the chip writes 288 */
        assert(!j3_mali_out_in(&q, 0, lo, 280u * 2880u) && !j3_mali_out_in(&q, 0, lo, 288u * 2880u - 1u) && j3_mali_out_in(&q, 0, lo, 288u * 2880u));
    }
    assert(j3_mali_find_parts(0x03u, 2, 8, 3) == 2 && j3_mali_find_parts(0x07u, 2, 8, 3) == 3 && j3_mali_find_parts(0x1fu, 2, 8, 3) == 5);
    assert(j3_mali_find_parts(0x13u, 2, 8, 3) == 5 && j3_mali_find_parts(0x23u, 2, 8, 3) == 2 && j3_mali_find_parts(0x3fu, 2, 8, 3) == -1 && j3_mali_find_parts(0x93u, 2, 8, 3) == -1);
    /* parts of the graphics memory: two or three neighbours for Maps, never backboardd's 0 and 1, never past the end */
    assert(j3_mali_find_parts(0x00u, 2, 8, 2) == 2 && j3_mali_find_parts(0x07u, 2, 8, 2) == 3 && j3_mali_find_parts(0x2bu, 2, 8, 2) == 6);
    assert(j3_mali_find_parts(0x57u, 2, 8, 2) == -1 && j3_mali_find_parts(0x57u, 2, 8, 1) == 3 && j3_mali_find_parts(0x7fu, 2, 8, 2) == -1);
    assert(j3_mali_find_parts(0x7fu, 2, 8, 1) == 7 && j3_mali_find_parts(0xffu, 2, 8, 1) == -1);
    puts("mali OK");
    return 0;
}
