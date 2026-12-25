/* Host test of tools/xnushim_j3/pwroff.h: order and values as in Samsung's sc8830_power_off. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint32_t log_[16][2], n, opens, reads;
static int OFF_WRITE(uint32_t r, uint32_t v) { assert(n < 16); log_[n][0] = r; log_[n++][1] = v; return -1; }   /* as when it reads back differently */
static int OFF_READ(uint32_t r, uint32_t *v) { assert(r == 0x950); *v = opens && ++reads >= opens ? 0xee7f : 0x6e7f; return 0; }
#include "../tools/xnushim_j3/pwroff.h"
int main(void)
{
    static const uint32_t want[4][2] = { { 0x814, 0x1fff }, { 0x950, 0x6e7f }, { 0x814, 0xfff }, { 0x810, 0x7fff } };
    uint32_t i;
    opens = 3;
    assert(power_off_steps() == 2 && n == 4);
    for (i = 0; i < 4; i++)
        assert(log_[i][0] == want[i][0] && log_[i][1] == want[i][1]);
    n = opens = 0;                      /* the protection stays closed: come back, processor supplies untouched */
    assert(power_off_steps() == 1 && n == 2);
    puts("pwroff ok");
    return 0;
}
