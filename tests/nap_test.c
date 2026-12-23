/* tools/xnushim_j3/nap.h: never sleep past the expected end, even when the sleep takes 2 ms longer than asked. */
#include <stdio.h>
#include "../tools/xnushim_j3/nap.h"
int main(void)
{
    struct nap_hist h = { { 0 }, 0 };
    uint32_t t;
    for (t = 0; t < 40000u; t++) {
        uint32_t n = nap_ms(t);
        if (n > NAP_MAX_MS || (n && (uint64_t)(n + 2u) * 32768u > (uint64_t)t * 1000u)) {
            printf("nap FAILED at %u\n", t);
            return 1;
        }
    }
    if (nap_ms(~0u) != NAP_MAX_MS || nap_ms(6u * 33u) != 3u || nap_ms(3u * 33u))
        return printf("nap FAILED: values\n"), 1;
    nap_note(&h, 300u); nap_note(&h, 200u); nap_note(&h, 250u);
    if (nap_expect(&h))
        return printf("nap FAILED: too early\n"), 1;
    nap_note(&h, 400u);
    if (nap_expect(&h) != 200u)
        return printf("nap FAILED: shortest\n"), 1;
    nap_note(&h, 260u); nap_note(&h, 270u);
    if (nap_expect(&h) != 250u)
        return printf("nap FAILED: old value kept\n"), 1;
    printf("nap OK\n");
    return 0;
}
