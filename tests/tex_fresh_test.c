/* gpu/ios-gl/tex_fresh.h: an app draws numbers into three surfaces in turn; every picture must show the newest. */
#include <stdio.h>
#include "../gpu/ios-gl/tex_fresh.h"
static int run(int fix)
{
    uint32_t seed[3] = { 1, 1, 1 }, content[3] = { 0 }, copied[3] = { 0 }, seen[3] = { 0 }, tex[3] = { 0 }, i, old = 0;
    for (i = 1; i <= 300u; i++) {
        uint32_t k = i % 3u;
        content[k] = i;
        seed[k] += 1u;
        if (!copied[k] || (fix && tex_stale(copied[k], seen[k], seed[k], 0))) {
            seen[k] = copied[k] = seed[k];
            tex[k] = content[k];
        }
        old += tex[k] != i;
    }
    return (int)old;
}
int main(void)
{
    if (run(0) != 297 || run(1) != 0)
        return printf("tex_fresh FAILED: %d %d\n", run(0), run(1)), 1;
    if (tex_stale(0, 1, 2, 0) || tex_stale(5, 5, 6, 1) || tex_stale(5, 5, 5, 0) || !tex_stale(5, 5, 6, 0))
        return printf("tex_fresh FAILED: rules\n"), 1;
    printf("tex_fresh OK\n");
    return 0;
}
