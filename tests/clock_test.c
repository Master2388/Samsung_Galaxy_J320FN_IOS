/* Ticks of the 32768 Hz clock to microseconds, as in exy_div0_usec (tools/xnushim_j3/taps.S). */
#include <stdint.h>
#include <stdio.h>
int main(void)
{
    uint32_t t;
    for (t = 0; t < 32768u; t++) {
        uint32_t us = (t * 15625u) >> 9;
        if (us != (uint32_t)((uint64_t)t * 1000000u / 32768u) || us > 999999u) {
            printf("clock FAILED at %u\n", t);
            return 1;
        }
    }
    printf("clock OK\n");
    return 0;
}
