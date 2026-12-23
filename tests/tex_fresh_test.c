/* gpu/ios-gl/tex_fresh.h: an app draws numbers into surfaces in turn; every picture must show the newest.
 * The surface behaves as in iOS 9: the real seed rises with the app's writes; IOSurfaceLock gives our program only the seed
 * of its own last writing unlock. */
#include <stdio.h>
#include "../gpu/ios-gl/tex_fresh.h"
/* 0: never look again (Run 174), 1: seed from IOSurfaceLock (Run 175), 2: tex_seed(IOSurfaceGetSeed) */
static int run(int way, uint32_t first_seed, uint32_t *copies)
{
    uint32_t seed[3], content[3] = { 0 }, copied[3] = { 0 }, seen[3] = { 0 }, tex[3] = { 0 }, linked[3] = { 0 }, i, old = 0;
    const uint32_t from_lock = 0;       /* we never write into the app's surfaces */
    *copies = 0;
    for (i = 0; i < 3u; i++)
        seed[i] = first_seed;
    for (i = 1; i <= 300u; i++) {
        uint32_t k = i % 3u, draw;
        content[k] = i;
        if (i > 3u)
            seed[k]++;
        for (draw = 0; draw < 4u; draw++)
            if (!linked[k] || (way && tex_stale(copied[k], seen[k], seed[k], 0))) {
                linked[k] = 1;
                seen[k] = seed[k];
                copied[k] = way == 2 ? tex_seed(seed[k]) : from_lock;
                tex[k] = content[k];
                ++*copies;
            }
        old += tex[k] != i;
    }
    return (int)old;
}
int main(void)
{
    uint32_t c0, c1, c2, c3;
    int a = run(0, 1, &c0), b = run(1, 1, &c1), c = run(2, 1, &c2), d = run(2, 0, &c3);
    if (a != 297 || b != 297 || c || d || c2 != 300u || c3 != 300u)
        return printf("tex_fresh FAILED: %d %d %d %d, copies %u %u\n", a, b, c, d, c2, c3), 1;
    if (tex_stale(0, 1, 2, 0) || tex_stale(5, 5, 6, 1) || tex_stale(5, 5, 5, 0) || !tex_stale(5, 5, 6, 0) || !tex_seed(0))
        return printf("tex_fresh FAILED: rules\n"), 1;
    printf("tex_fresh OK (old pictures of 300: Run 175 %d, now %d)\n", b, c);
    return 0;
}
