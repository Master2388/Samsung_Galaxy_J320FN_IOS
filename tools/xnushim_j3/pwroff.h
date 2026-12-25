/* Switch the phone off, as sc8830_power_off does in Samsung's kernel (pm-scx35.c) for the power chip SC2723.  Register addresses:
 * chip_x35l/__regs_ana_sc2723_glb.h, from the power chip's window at 0x800.  Needs OFF_READ(reg, &v) and OFF_WRITE(reg, v).
 * With a charger connected the power chip starts the phone again and the bootloader shows its charging picture. */
#define OFF_LDO_DCDC 0x810u             /* processor, memory, core and the like; protected */
#define OFF_LDO      0x814u             /* the supplies of single parts */
#define OFF_PROT     0x950u             /* 0x6e7f opens the protection, bit 15 then reads 1 */
#define OFF_KEY      0x6e7fu

/* returns only if the power is still on: 1 = protection did not open, 2 = nothing happened */
static int power_off_steps(void)
{
    uint32_t i, v = 0;
    (void)OFF_WRITE(OFF_LDO, 0x1fffu);
    (void)OFF_WRITE(OFF_PROT, OFF_KEY);
    for (i = 0; i < 200u; i++)
        if (!OFF_READ(OFF_PROT, &v) && v & 0x8000u)
            break;
    if (i == 200u)
        return 1;
    (void)OFF_WRITE(OFF_LDO, 0xfffu);
    (void)OFF_WRITE(OFF_LDO_DCDC, 0x7fffu);
    return 2;
}
