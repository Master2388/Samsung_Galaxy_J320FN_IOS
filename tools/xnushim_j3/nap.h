/* How long to sleep while a chip works, instead of asking it all the time (mali.c; tests/nap_test.c).
 * Times in ticks of 32768 Hz.  A sleep of n ms takes n to n + 2 ms (Run 168 on), so wake 3 ms before the expected end and
 * watch closely from there.  0 = too short to sleep. */
#ifndef J3_NAP_H
#define J3_NAP_H
#include <stdint.h>
#define NAP_EARLY_MS 3u
#define NAP_MAX_MS   20u
static inline uint32_t nap_ms(uint32_t expected)
{
    uint32_t ms = expected > 32768u ? 1000u : expected * 1000u / 32768u;
    ms = ms > NAP_EARLY_MS ? ms - NAP_EARLY_MS : 0;
    return ms > NAP_MAX_MS ? NAP_MAX_MS : ms;
}
/* expected time of the next job: the shortest of the last four */
struct nap_hist { uint32_t t[4], n; };
static inline void nap_note(struct nap_hist *h, uint32_t t) { h->t[h->n++ & 3u] = t; }
static inline uint32_t nap_expect(const struct nap_hist *h)
{
    uint32_t i, m = h->t[0];
    if (h->n < 4u)
        return 0;
    for (i = 1; i < 4u; i++)
        if (h->t[i] < m)
            m = h->t[i];
    return m;
}
#endif
