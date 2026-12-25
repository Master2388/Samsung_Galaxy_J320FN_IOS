/* Host test of tools/xnushim_j3/sound.h: the steps end at the registers read in TWRP while Samsung's driver played (docs/SOUND.md). */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t reg[0x1000 / 4], fail_at = ~0u, writes, waited, amp_early;
static int SND_RD(uint32_t r, uint32_t *v) { assert(r < 0x1000 && !(r & 3)); *v = reg[r / 4]; return 0; }
static int SND_WR(uint32_t r, uint32_t v)
{
    assert(v <= 0xffff);
    writes++;
    if (r == fail_at) return -1;
    if (r == 0x600 && v & 1u << 13 && !(v & 1u << 11 && (reg[0x614 / 4] >> 13) == 7)) amp_early = 1;  /* never without the voltage limit */
    reg[r / 4] = v;
    return 0;
}
static void SND_WAIT(uint32_t ms) { waited += ms; }
#include "../tools/xnushim_j3/sound.h"
int main(void)
{
    static const uint16_t twrp[][3] = {         /* register, value read, bits that belong to playing */
        { 0x00, 0xab10, 0xeb10 }, { 0x04, 0xfc81, 0xfc01 }, { 0x08, 0xb400, 0xe000 }, { 0x0c, 0x473c, 0x3f00 }, { 0x14, 0xe000, 0xe000 },
        { 0x1c, 0x0900, 0x0900 }, { 0x24, 0x9050, 0x9190 }, { 0x2c, 0x2000, 0xf000 }, { 0x34, 0x2000, 0xff00 }, { 0x44, 0x4800, 0xe000 },
        { 0x48, 0x8000, 0xf000 }, { 0x5c, 0xee1e, 0xff06 }, { 0x8c, 0x2200, 0x0200 } };
    static uint32_t pcm[SND_SAMPLES / 2];
    uint32_t i, before[0x1000 / 4], start;
    for (start = 0; start < 2; start++) {
        for (i = 0; i < 0x400; i++) reg[i] = start ? 0xffff : 0;
        reg[0x600 / 4] &= ~(1u << 13);
        memcpy(before, reg, sizeof(reg));
        assert(!snd_run(snd_supply, SND_N(snd_supply), 1) && !snd_run(snd_path, SND_N(snd_path), 1));
        assert(!(reg[0x600 / 4] & 1u << 13));
        assert(!snd_run(snd_amp_on, SND_N(snd_amp_on), 1) && !amp_early);
        for (i = 0; i < sizeof(twrp) / sizeof(twrp[0]); i++)
            assert((reg[(0x600 + twrp[i][0]) / 4] & twrp[i][2]) == (twrp[i][1] & twrp[i][2]));
        assert(!(reg[0x80c / 4] & 0xe00) && reg[0x8a4 / 4] == 0);
        assert(!snd_run(snd_off, SND_N(snd_off), 0));
        assert(!(reg[0x600 / 4] & 0xab00) && !(reg[0x604 / 4] & 0xf000) && !(reg[0x800 / 4] & 0x10) && !(reg[0x804 / 4] & 3) && !(reg[0x808 / 4] & 0x10));
        assert((reg[0x808 / 4] & ~0x10u) == (before[0x808 / 4] & ~0x10u) && (reg[0x800 / 4] & ~0x10u) == (before[0x800 / 4] & ~0x10u));
    }
    memset(reg, 0, sizeof(reg));                /* a step that fails stops switching on, but not switching off */
    fail_at = 0x614; assert(snd_run(snd_path, SND_N(snd_path), 1) == 1 && !(reg[0x600 / 4] & 1u << 15));
    reg[0x600 / 4] = 0xffff; fail_at = 0x648; reg[0x648 / 4] = 0xffff;
    assert(snd_run(snd_off, SND_N(snd_off), 0) == 1 && !(reg[0x600 / 4] & 0xab00));
    snd_tone(pcm);
    for (i = 0; i < SND_SAMPLES; i++) {
        int s = (int16_t)(pcm[i / 2] >> (i & 1 ? 16 : 0));
        assert(abs(s) <= SND_PEAK + 2);
        if (i >= 512 && i < SND_SAMPLES - SND_QUIET - 512) assert(fabs(s - SND_PEAK * sin(2 * M_PI * i / 44.1)) < 4);
        if (i >= SND_SAMPLES - SND_QUIET || !i) assert(!s);
    }
    assert(SND_SAMPLES % 160 == 0 && SND_QUIET >= 480 && SND_SAMPLES * 2 <= 0x10000);
    puts("sound ok");
    return 0;
}
