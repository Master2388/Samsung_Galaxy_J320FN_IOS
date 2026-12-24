/* Real rest (WFI) for idle cores (smp.c, taps.S; tests/rest_test.c).
 *
 * Run 125 took the kernel's WFI out because the phone froze with it.  Samsung's setup_autopd_mode (pm-scx35.c) shows what this chip can
 * do when its cores wait: stop the clock of the whole processor block, with the interrupt controller in it that would have to wake it
 * (Samsung opens a second way to wake it, we have none), or take the power from a core, the block or the bus.  All of that is switched
 * off here before the first rest and read back; if one bit stays, the cores never rest.  Names: __regs_ap_ahb_rf.h, __regs_pmu_apb_rf.h.
 * The provider defines rest_rd(block, offset) and rest_wr(block, offset, value); block 0 = AP AHB, 1 = PMU. */
#define REST_REGS  10u
#define REST_CLR   0x2000u              /* writing here clears the bits written */
#define REST_START (5u * 60u)           /* 1/60 s after the display started (Run 224: 150 s).  Timers are only on time once idle cores rest */
#define REST_AGAIN (60u * 60u)
static const struct { uint8_t block, off; uint32_t bits; } rest_reg[REST_REGS] = {
    { 0, 0x0cu, 0x00003330u },          /* cores 0 and 1: automatic sleep, off while waiting, asleep */
    { 0, 0x10u, 0x0000003bu },          /* clocks that stop by themselves: cores, debug, memory paths, bus */
    { 0, 0x3cu, 0x0000001fu },          /* processor: core, system, deep and light sleep, sleep with the cores */
    { 0, 0x44u, 0x00000001u },          /* core 0, core 1: off by itself */
    { 0, 0x48u, 0x00000001u },
    { 1, 0x00u, 0x01000000u },          /* power: processor block, core 0, core 1, bus system, memory system: off by itself */
    { 1, 0x04u, 0x21000000u },          /* 29: off while waiting */
    { 1, 0x08u, 0x21000000u },
    { 1, 0x18u, 0x01000000u },
    { 1, 0x5cu, 0x01000000u },
};
enum { REST_NEW, REST_READY, REST_REFUSED };
static struct { uint32_t state, dark, ticks, next, was[REST_REGS], left; } rest;     /* was: before we changed anything; left: registers that kept a bit */

static void rest_look(void)
{
    static uint32_t seen;
    uint32_t i;
    for (i = 0; i < REST_REGS && !seen; i++)
        rest.was[i] = rest_rd(rest_reg[i].block, rest_reg[i].off);
    seen = 1;
}

static void rest_prepare(void)
{
    uint32_t i;
    rest_look();
    for (i = 0; i < REST_REGS; i++)
        if (rest_rd(rest_reg[i].block, rest_reg[i].off) & rest_reg[i].bits)
            rest_wr(rest_reg[i].block, REST_CLR + rest_reg[i].off, rest_reg[i].bits);
    for (rest.left = 0, i = 0; i < REST_REGS; i++)
        if (rest_rd(rest_reg[i].block, rest_reg[i].off) & rest_reg[i].bits)
            rest.left |= 1u << i;
    rest.state = rest.left ? REST_REFUSED : REST_READY;
}

/* 60 times a second.  1 = idle cores may rest.  Run 223 only with the screen off, since Run 224 always, but not until shortly after the display has started.
 * The settings are looked at again when the screen goes on or off and once a minute: something else may have changed them. */
static uint32_t rest_tick(uint32_t dark)
{
    dark = dark != 0;
    if (rest.ticks < REST_START) {
        rest.ticks++;
        rest.dark = dark;
        rest.next = 0;
        return 0;
    }
    if (dark != rest.dark || !rest.next) {
        rest.dark = dark;
        rest.next = REST_AGAIN;
        rest_prepare();
    }
    rest.next--;
    return rest.state == REST_READY;
}

/* What ended each rest, for the log.  key: number of the waiting interrupt, 1022 or 1023 = none; + 0x400: IRQ, + 0x800: FIQ asked for.
 * Each core has its own; the rarest reasons share the last place once the others are taken. */
#define REST_WHY 8u
struct rest_log { uint32_t key[REST_WHY], n[REST_WHY], all, ticks; } __attribute__((aligned(64)));
static void rest_note(struct rest_log *l, uint32_t key, uint32_t ticks)
{
    uint32_t i;
    l->all++;
    l->ticks += ticks;
    for (i = 0; i < REST_WHY - 1u && l->n[i]; i++)
        if (l->key[i] == key) {
            l->n[i]++;
            return;
        }
    l->key[i] = i < REST_WHY - 1u ? key : 0xfffu;
    l->n[i]++;
}
