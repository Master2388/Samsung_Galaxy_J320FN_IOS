/*
 * Internal eMMC driver for the SM-J320FN (Spreadtrum sdhost-3.0 controller
 * at 0x20600000, GIC ID 92).  Polled version of the stock Linux driver
 * drivers/mmc/host/sdhost.c + sdhost.h (branch 3.10.100, j3xnlte).
 *
 * Scope for M2 bring-up:
 *   - host clock gate/mux (clk_emmc parent clk_384m, 384 MHz base)
 *   - controller reset, 400 kHz identification clock, SDMA transfers
 *   - eMMC identification: CMD0/1/2/3/9/7/16/8(EXT_CSD)/13
 *   - single-block reads (CMD17) and MBR/GPT partition table printout
 *
 * The microSD controller is intentionally not touched (slot damaged).
 */
#include "emmc.h"
#include "timer.h"
#include "../soc.h"
#include "../log.h"
#include "../lib/string.h"

/* Controller register offsets (sdhost.h) */
#define SH_SYS_ADDR        0x00u
#define SH_BLK_SIZE        0x04u
#define SH_BLK_CNT16       0x06u
#define SH_ARG             0x08u
#define SH_TR_AND_CMD      0x0cu
#define SH_RESPONSE        0x10u
#define SH_PRES_STATE      0x24u
#define SH_HOST_CTRL       0x28u
#define SH_CLK_CTRL        0x2cu
#define SH_TIMEOUT         0x2eu
#define SH_RST             0x2fu
#define SH_INT_ST          0x30u
#define SH_INT_ST_EN       0x34u
#define SH_INT_SIG_EN      0x38u
#define SH_HOST_CTRL_2     0x3eu
#define SH_DELAY_WRITE     0x80u
#define SH_DELAY_READ_POS  0x84u
#define SH_DELAY_READ_NEG  0x88u

/* Interrupt bits */
#define INT_CMD_END        0x00000001u
#define INT_TRAN_END       0x00000002u
#define INT_DMA_END        0x00000008u
#define INT_ERR            0x00008000u
#define INT_ERR_CMD_TIMEOUT 0x00010000u
#define INT_ERR_CMD_CRC    0x00020000u
#define INT_ERR_CMD_END    0x00040000u
#define INT_ERR_CMD_INDEX  0x00080000u
#define INT_ERR_DATA_TIMEOUT 0x00100000u
#define INT_ERR_DATA_CRC   0x00200000u
#define INT_ERR_DATA_END   0x00400000u
#define INT_ERR_CUR_LIMIT  0x00800000u
#define INT_ERR_ACMD       0x01000000u
#define INT_ERR_ADMA       0x02000000u

#define INT_ERR_ANY (INT_ERR | INT_ERR_CMD_TIMEOUT | INT_ERR_CMD_CRC | \
    INT_ERR_CMD_END | INT_ERR_CMD_INDEX | INT_ERR_DATA_TIMEOUT | \
    INT_ERR_DATA_CRC | INT_ERR_DATA_END | INT_ERR_CUR_LIMIT | \
    INT_ERR_ACMD | INT_ERR_ADMA)

/* Response type field values (sdhost.h) */
#define RSP_NONE     0x00u
#define RSP_136      0x09u  /* CRC check + 136-bit */
#define RSP_48       0x1au  /* index+CRC check + 48-bit */
#define RSP_48_BUSY  0x1bu  /* R1B */
#define RSP_R3       0x02u  /* 48-bit, no CRC/index check */

/* Card status error bits (include/linux/mmc/mmc.h R1_*) */
#define R1_ERR_MASK  0xfdff8080u

#define EMMC_BASE_CLK 384000000u
#define EMMC_INIT_CLK 400000u
#define EMMC_FAST_CLK 24000000u  /* SDR12-safe, div=7 -> 24 MHz exact */
#define EMMC_DLY_WRITE 0x34u
#define EMMC_DLY_RPOS  0x08u
#define EMMC_DLY_RNEG  0x08u
#define EMMC_DMA_MAX_BLOCKS 64u  /* 32 KiB inside the 1 MiB scratch window */

static uint8_t data_timeout_val;
static uint32_t card_rca;
static uint32_t card_sectors;
static int card_ready;

/* ---- register helpers ---- */
static inline uint32_t sh_rd32(uint32_t off) { return mmio_read32(EMMC_BASE + off); }
static inline void sh_wr32(uint32_t off, uint32_t v) { mmio_write32(EMMC_BASE + off, v); }
static inline uint16_t sh_rd16(uint32_t off) { return mmio_read16(EMMC_BASE + off); }
static inline void sh_wr16(uint32_t off, uint16_t v) { mmio_write16(EMMC_BASE + off, v); }
static inline uint8_t sh_rd8(uint32_t off) { return mmio_read8(EMMC_BASE + off); }
static inline void sh_wr8(uint32_t off, uint8_t v) { mmio_write8(EMMC_BASE + off, v); }

static void sdhost_disable_all_int(void)
{
    sh_wr32(SH_INT_SIG_EN, 0);
    sh_wr32(SH_INT_ST_EN, 0);
    sh_wr32(SH_INT_ST, 0xffffffffu);
}

static void sdhost_reset(uint8_t mask)
{
    /* sdhost.h _sdhost_reset(): EMMC reset bit is always set. */
    sh_wr8(SH_RST, (uint8_t)(0x08u | mask));
    for (uint32_t i = 0; i < 1000000u; i++) {
        if (!(sh_rd8(SH_RST) & mask))
            break;
    }
}

static uint32_t sdhost_calc_div(uint32_t base_clk, uint32_t clk)
{
    uint32_t n;
    if (base_clk <= clk)
        return 0;
    n = base_clk / clk;
    n >>= 1;
    if (n)
        n--;
    if ((base_clk / ((n + 1u) << 1)) > clk)
        n++;
    if (n > 2046u)
        n = 2046u;
    return n;
}

static uint8_t sdhost_calc_timeout(uint32_t clock, uint8_t tval)
{
    uint32_t target = tval * clock;
    uint32_t cur = 1u << 16;
    int count = 0;
    while (target > cur) {
        count++;
        cur <<= 1;
    }
    count--;
    if (count < 0 || count >= 0x0f)
        count = 0x0e;
    return (uint8_t)count;
}

static void sdhost_set_clock(uint32_t hz)
{
    if (hz == 0) {
        sh_wr16(SH_CLK_CTRL, 0);
        return;
    }
    uint32_t div = sdhost_calc_div(EMMC_BASE_CLK, hz);
    sh_wr16(SH_CLK_CTRL, 0);
    uint16_t ctrl = (uint16_t)(((div & 0x300u) >> 2) |
                               ((div & 0xffu) << 8) | 0x1u);
    sh_wr16(SH_CLK_CTRL, ctrl);
    for (uint32_t i = 0; i < 1000000u; i++) {
        if (sh_rd16(SH_CLK_CTRL) & 0x2u)
            break;
    }
    uint16_t v = sh_rd16(SH_CLK_CTRL);
    sh_wr16(SH_CLK_CTRL, (uint16_t)(v | 0x4u));
    data_timeout_val = sdhost_calc_timeout(hz, 3);
}

static int sdhost_host_init(void)
{
    /* clk_emmc = <&clk_384m> (parent index 3), gate AHB_EB bit 11. */
    sh_wr32(SH_INT_SIG_EN, 0);
    sh_wr32(SH_INT_ST_EN, 0);
    sh_wr32(SH_INT_ST, 0xffffffffu);

    reg_set(REG_AP_AHB_AHB_EB, 1u << 11);
    reg_rmw(REG_AP_CLK_EMMC_CFG, 0x3u, 0x3u);
    dsb();

    sdhost_disable_all_int();
    sdhost_reset(0x01);   /* _RST_ALL */
    sh_wr32(SH_DELAY_WRITE, EMMC_DLY_WRITE);
    sh_wr32(SH_DELAY_READ_POS, EMMC_DLY_RPOS);
    sh_wr32(SH_DELAY_READ_NEG, EMMC_DLY_RNEG);

    /* 1-bit bus, SDMA, SDR12 legacy timing. */
    sh_wr8(SH_HOST_CTRL, 0x00);
    sh_wr16(SH_HOST_CTRL_2, 0x0000);
    sdhost_set_clock(EMMC_INIT_CLK);
    return 0;
}

static void sdhost_read_response(uint16_t rsp_type, uint32_t *resp)
{
    uint32_t kind = rsp_type & 0x3u;
    if (kind == 0)
        return;
    if (kind == 1) {
        /* 136-bit response, CRC stripped exactly as __getRsp() does. */
        for (uint32_t i = 0; i < 4u; i++) {
            uint32_t addr = SH_RESPONSE + (3u - i) * 4u;
            resp[i] = sh_rd32(addr) << 8;
            if (i != 3u)
                resp[i] |= sh_rd8(addr - 1u);
        }
    } else {
        resp[0] = sh_rd32(SH_RESPONSE);
    }
}

/*
 * Generic command (no data).  wait_normal is INT_CMD_END, plus
 * INT_TRAN_END for R1B commands.  Returns 0 on success, negative on
 * controller/card error; *err_status receives the raw INT_ST on failure.
 */
static int sdhost_cmd(uint8_t index, uint32_t arg, uint16_t rsp_type,
                      uint32_t wait_normal, uint32_t *resp,
                      uint32_t *err_status)
{
    sdhost_disable_all_int();
    sh_wr8(SH_TIMEOUT, data_timeout_val);
    sh_wr32(SH_INT_ST, 0xffffffffu);

    uint32_t filter = wait_normal | INT_ERR_ANY;
    sh_wr32(SH_INT_ST_EN, filter);
    sh_wr32(SH_INT_SIG_EN, filter);

    sh_wr32(SH_ARG, arg);
    uint32_t cmd_field = ((uint32_t)index << 8) | rsp_type;
    sh_wr32(SH_TR_AND_CMD, (cmd_field << 16) | 0u);

    uint32_t got = 0;
    uint64_t t0 = timer_us();
    for (;;) {
        uint32_t st = sh_rd32(SH_INT_ST);
        if (st) {
            sh_wr32(SH_INT_ST, st);
            if (st & INT_ERR_ANY) {
                if (err_status)
                    *err_status = st;
                sdhost_reset(0x02u | 0x04u); /* CMD | DATA */
                sdhost_disable_all_int();
                return -1;
            }
            if (st & INT_CMD_END) {
                sdhost_read_response(rsp_type, resp);
                got |= INT_CMD_END;
            }
            if (st & INT_DMA_END)
                got |= INT_DMA_END;
            if (st & INT_TRAN_END)
                got |= INT_TRAN_END;
            if ((got & wait_normal) == wait_normal)
                break;
        }
        if (timer_us() - t0 > 1000000ull) {
            if (err_status)
                *err_status = 0xffffffffu;
            sdhost_reset(0x02u | 0x04u);
            sdhost_disable_all_int();
            return -2;
        }
    }
    sdhost_disable_all_int();
    return 0;
}

/*
 * Data read: single-block CMD17/CMD8 or multi-block CMD18 (+CMD12 stop),
 * 512-byte blocks, SDMA into EMMC_DMA_BUF.  Mirrors the transfer mode and
 * interrupt handling in sdhost.c _sendCmd()/_irq().
 */
static int sdhost_read_blocks_raw(uint8_t index, uint32_t arg,
                                  uint32_t blocks, uint8_t *dst,
                                  uint32_t *err_status)
{
    if (blocks == 0 || blocks > EMMC_DMA_MAX_BLOCKS) {
        if (err_status)
            *err_status = 0xdead0001u;
        return -4;
    }
    int multi = (blocks > 1);

    sdhost_disable_all_int();
    sh_wr8(SH_TIMEOUT, data_timeout_val);
    sh_wr16(SH_BLK_SIZE, (uint16_t)(512u | 0x7000u));
    sh_wr16(SH_BLK_CNT16, (uint16_t)blocks);
    sh_wr32(SH_SYS_ADDR, EMMC_DMA_BUF);

    uint32_t filter = INT_CMD_END | INT_TRAN_END | INT_DMA_END | INT_ERR_ANY;
    sh_wr32(SH_INT_ST, 0xffffffffu);
    sh_wr32(SH_INT_ST_EN, filter);
    sh_wr32(SH_INT_SIG_EN, filter);

    sh_wr32(SH_ARG, arg);
    uint32_t cmd_field = ((uint32_t)index << 8) | (1u << 5) | RSP_48;
    uint32_t trans = (uint32_t)((multi ? 1u : 0u) << 5) |
                     (1u << 4) | (multi ? (1u << 1) : 0u) | 1u;
    sh_wr32(SH_TR_AND_CMD, (cmd_field << 16) | trans);

    uint32_t got = 0, rsp = 0;
    uint64_t t0 = timer_us();
    for (;;) {
        uint32_t st = sh_rd32(SH_INT_ST);
        if (st) {
            sh_wr32(SH_INT_ST, st);
            if (st & INT_ERR_ANY) {
                if (err_status)
                    *err_status = st;
                sdhost_reset(0x02u | 0x04u);
                sdhost_disable_all_int();
                return -1;
            }
            if (st & INT_CMD_END) {
                sdhost_read_response(RSP_48, &rsp);
                got |= INT_CMD_END;
            }
            if (st & INT_DMA_END) {
                /* sdhost.c IRQ does this on DMA_END. */
                sh_wr32(SH_SYS_ADDR, sh_rd32(SH_SYS_ADDR));
                got |= INT_DMA_END;
            }
            if (st & INT_TRAN_END)
                got |= INT_TRAN_END;
            if ((got & (INT_CMD_END | INT_TRAN_END)) ==
                (INT_CMD_END | INT_TRAN_END))
                break;
        }
        if (timer_us() - t0 > 2000000ull) {
            if (err_status)
                *err_status = 0xfffffffeu;
            sdhost_reset(0x02u | 0x04u);
            sdhost_disable_all_int();
            return -2;
        }
    }
    sdhost_disable_all_int();
    if (rsp & R1_ERR_MASK) {
        if (err_status)
            *err_status = rsp;
        return -3;
    }

    if (multi) {
        /* STOP_TRANSMISSION, R1B (mmc core stop command). */
        uint32_t stop_rsp = 0, stop_err = 0;
        if (sdhost_cmd(12, 0, RSP_48_BUSY,
                       INT_CMD_END | INT_TRAN_END, &stop_rsp,
                       &stop_err) != 0) {
            if (err_status)
                *err_status = stop_err;
            return -5;
        }
    }

    dmb();
    memcpy(dst, (const void *)(uintptr_t)EMMC_DMA_BUF,
           (size_t)blocks * 512u);
    return 0;
}

static int sdhost_read_data(uint8_t index, uint32_t arg, uint8_t *dst,
                            uint32_t *err_status)
{
    return sdhost_read_blocks_raw(index, arg, 1, dst, err_status);
}

/* Single-block write (CMD24, SDMA, R1 response). */
static int sdhost_write_data(uint8_t index, uint32_t arg, const uint8_t *src,
                             uint32_t *err_status)
{
    memcpy((void *)(uintptr_t)EMMC_DMA_BUF, src, 512);
    dmb();
    dsb();

    sdhost_disable_all_int();
    sh_wr8(SH_TIMEOUT, data_timeout_val);
    sh_wr16(SH_BLK_SIZE, (uint16_t)(512u | 0x7000u));
    sh_wr16(SH_BLK_CNT16, 1);
    sh_wr32(SH_SYS_ADDR, EMMC_DMA_BUF);

    uint32_t filter = INT_CMD_END | INT_TRAN_END | INT_DMA_END | INT_ERR_ANY;
    sh_wr32(SH_INT_ST, 0xffffffffu);
    sh_wr32(SH_INT_ST_EN, filter);
    sh_wr32(SH_INT_SIG_EN, filter);

    sh_wr32(SH_ARG, arg);
    uint32_t cmd_field = ((uint32_t)index << 8) | (1u << 5) | RSP_48;
    /* trans: single block, write (read bit 0), DMA = 1 */
    sh_wr32(SH_TR_AND_CMD, (cmd_field << 16) | 1u);

    uint32_t got = 0, rsp = 0;
    uint64_t t0 = timer_us();
    for (;;) {
        uint32_t st = sh_rd32(SH_INT_ST);
        if (st) {
            sh_wr32(SH_INT_ST, st);
            if (st & INT_ERR_ANY) {
                if (err_status)
                    *err_status = st;
                sdhost_reset(0x02u | 0x04u);
                sdhost_disable_all_int();
                return -1;
            }
            if (st & INT_CMD_END) {
                sdhost_read_response(RSP_48, &rsp);
                got |= INT_CMD_END;
            }
            if (st & INT_DMA_END) {
                sh_wr32(SH_SYS_ADDR, sh_rd32(SH_SYS_ADDR));
                got |= INT_DMA_END;
            }
            if (st & INT_TRAN_END)
                got |= INT_TRAN_END;
            if ((got & (INT_CMD_END | INT_TRAN_END)) ==
                (INT_CMD_END | INT_TRAN_END))
                break;
        }
        if (timer_us() - t0 > 2000000ull) {
            if (err_status)
                *err_status = 0xfffffffeu;
            sdhost_reset(0x02u | 0x04u);
            sdhost_disable_all_int();
            return -2;
        }
    }
    sdhost_disable_all_int();
    if (rsp & R1_ERR_MASK) {
        if (err_status)
            *err_status = rsp;
        return -3;
    }

    /* Wait for the card to finish programming (R1 ready-for-data, transfer state). */
    for (int i = 0; i < 200; i++) {
        uint32_t st_rsp = 0;
        if (sdhost_cmd(13, card_rca << 16, RSP_48, INT_CMD_END,
                       &st_rsp, 0) == 0) {
            if ((st_rsp & 0x00000100u) && ((st_rsp & 0x00001e00u) == 0x800u))
                return 0;
        }
        timer_delay_ms(1);
    }
    if (err_status)
        *err_status = 0xfffffffc;
    return -6;
}

static uint32_t unstuff_bits(const uint32_t *resp, int start, int size)
{
    int off = 3 - (start / 32);
    int shft = start & 31;
    uint32_t mask = (size >= 32) ? 0xffffffffu : ((1u << size) - 1u);
    uint32_t res = resp[off] >> shft;
    if (size + shft > 32)
        res |= resp[off - 1] << (32 - shft);
    return res & mask;
}

static void print_cid(const uint32_t *cid)
{
    char name[8];
    for (int i = 0; i < 6; i++)
        name[i] = (char)unstuff_bits(cid, 96 - i * 8, 8);
    name[6] = '\0';
    log_printf("eMMC CID: %08x %08x\n", cid[0], cid[1]);
    log_printf("eMMC CID: %08x %08x '%s'\n", cid[2], cid[3], name);
}

void emmc_demo(void);

int emmc_init(void)
{
    uint32_t rsp[4];
    uint32_t err = 0;

    card_ready = 0;
    sdhost_host_init();
    timer_delay_ms(2);  /* >= 74 clocks at 400 kHz before the first command */
    log_printf("eMMC clk=%04x ctrl=%02x\n", sh_rd16(SH_CLK_CTRL),
               sh_rd8(SH_HOST_CTRL));

    /* CMD0: GO_IDLE_STATE */
    if (sdhost_cmd(0, 0, RSP_NONE, INT_CMD_END, rsp, &err) != 0) {
        log_printf("eMMC CMD0 fail err=%08x\n", err);
        return -1;
    }
    timer_delay_ms(2);

    /* CMD1: SEND_OP_COND until OCR ready (HCS + 0x40FF8080). */
    int ready = 0;
    uint32_t ocr = 0;
    for (int i = 0; i < 200; i++) {
        err = 0;
        if (sdhost_cmd(1, 0x40ff8080u, RSP_R3, INT_CMD_END, rsp, &err) == 0) {
            ocr = rsp[0];
            if (ocr & 0x80000000u) {
                ready = 1;
                break;
            }
        } else {
            log_printf("eMMC CMD1 try %d err=%08x\n", i, err);
        }
        timer_delay_ms(2);
    }
    if (!ready) {
        log_printf("eMMC CMD1 timeout ocr=%08x\n", ocr);
        return -2;
    }
    log_printf("eMMC OCR=%08x ready\n", ocr);

    /* CMD2: ALL_SEND_CID (R2) */
    uint32_t cid[4] = {0, 0, 0, 0};
    if (sdhost_cmd(2, 0, RSP_136, INT_CMD_END, cid, &err) != 0) {
        log_printf("eMMC CMD2 fail err=%08x\n", err);
        return -3;
    }
    print_cid(cid);

    /* CMD3: SEND_RELATIVE_ADDR */
    if (sdhost_cmd(3, 0, RSP_48, INT_CMD_END, rsp, &err) != 0) {
        log_printf("eMMC CMD3 fail err=%08x\n", err);
        return -4;
    }
    card_rca = (rsp[0] >> 16) & 0xffffu;
    log_printf("eMMC RCA=%04x status=%08x\n", card_rca, rsp[0]);

    /* CMD9: SEND_CSD (R2) */
    uint32_t csd[4] = {0, 0, 0, 0};
    if (sdhost_cmd(9, card_rca << 16, RSP_136, INT_CMD_END, csd, &err) != 0) {
        log_printf("eMMC CMD9 fail err=%08x\n", err);
    } else {
        uint32_t structure = unstuff_bits(csd, 126, 2);
        uint32_t csize = unstuff_bits(csd, 62, 12);
        log_printf("eMMC CSD %08x %08x\n", csd[0], csd[1]);
        log_printf("eMMC CSD %08x %08x\n", csd[2], csd[3]);
        log_printf("eMMC csd_ver=%u c_size=%u\n", structure, csize);
    }

    /* CMD7: SELECT_CARD (R1B) */
    if (sdhost_cmd(7, card_rca << 16, RSP_48_BUSY,
                   INT_CMD_END | INT_TRAN_END, rsp, &err) != 0) {
        log_printf("eMMC CMD7 fail err=%08x\n", err);
        return -5;
    }
    log_printf("eMMC selected status=%08x\n", rsp[0]);

    /* CMD16: SET_BLOCKLEN 512 */
    if (sdhost_cmd(16, 512, RSP_48, INT_CMD_END, rsp, &err) != 0) {
        log_printf("eMMC CMD16 fail err=%08x\n", err);
    }

    /* Move from the 400 kHz identification clock to 24 MHz SDR12.  If the
     * first data transfer fails, drop back to 400 kHz and retry so the rest
     * of the demo still works. */
    sdhost_set_clock(EMMC_FAST_CLK);
    timer_delay_ms(2);
    log_printf("eMMC fast clk=%04x\n", sh_rd16(SH_CLK_CTRL));

    /* CMD8: SEND_EXT_CSD (512-byte data block) */
    uint8_t ext_csd[512];
    int rc = sdhost_read_data(8, 0, ext_csd, &err);
    if (rc != 0) {
        log_printf("eMMC CMD8 fail(24M) err=%08x\n", err);
        sdhost_set_clock(EMMC_INIT_CLK);
        timer_delay_ms(2);
        err = 0;
        rc = sdhost_read_data(8, 0, ext_csd, &err);
        log_printf("eMMC fallback 400k rc=%d\n", rc);
    }
    if (rc != 0) {
        log_printf("eMMC CMD8(EXT_CSD) fail err=%08x\n", err);
    } else {
        uint32_t rev = ext_csd[192];
        card_sectors = (uint32_t)ext_csd[212] |
                       ((uint32_t)ext_csd[213] << 8) |
                       ((uint32_t)ext_csd[214] << 16) |
                       ((uint32_t)ext_csd[215] << 24);
        log_printf("eMMC EXT_CSD rev=%u\n", rev);
        log_printf("eMMC sectors=%u (%u MB)\n", card_sectors,
                   (uint32_t)(((uint64_t)card_sectors * 512ull) >> 20));
    }

    /* CMD13: SEND_STATUS */
    if (sdhost_cmd(13, card_rca << 16, RSP_48, INT_CMD_END, rsp, &err) == 0)
        log_printf("eMMC status=%08x state=%u\n", rsp[0],
                   (rsp[0] >> 9) & 0xfu);

    card_ready = 1;
    return 0;
}

uint32_t emmc_sector_count(void)
{
    return card_sectors;
}

int emmc_read_block(uint32_t lba, void *dst512)
{
    if (!card_ready)
        return -1;
    uint32_t err = 0;
    int rc = sdhost_read_data(17, lba, (uint8_t *)dst512, &err);
    if (rc != 0)
        log_printf("eMMC read LBA %u fail rc=%d err=%08x\n", lba, rc, err);
    return rc;
}

int emmc_write_block(uint32_t lba, const void *src512)
{
    if (!card_ready)
        return -1;
    uint32_t err = 0;
    int rc = sdhost_write_data(24, lba, (const uint8_t *)src512, &err);
    if (rc != 0)
        log_printf("eMMC write LBA %u fail rc=%d err=%08x\n", lba, rc, err);
    return rc;
}

int emmc_read_blocks(uint32_t lba, uint32_t count, void *dst)
{
    if (!card_ready)
        return -1;
    if (count == 0 || count > EMMC_DMA_MAX_BLOCKS)
        return -4;
    if (count == 1)
        return emmc_read_block(lba, dst);
    uint32_t err = 0;
    int rc = sdhost_read_blocks_raw(18, lba, count, (uint8_t *)dst, &err);
    if (rc != 0)
        log_printf("eMMC multi LBA %u x%u fail rc=%d err=%08x\n",
                   lba, count, rc, err);
    return rc;
}

/* ---- MBR / GPT printout ---- */
struct gpt_part {
    char name[16];
    uint32_t first;
    uint32_t last;
};
static struct gpt_part gpt_parts[64];
static int gpt_part_count;

static const struct gpt_part *find_part(const char *name)
{
    for (int i = 0; i < gpt_part_count; i++) {
        if (strcmp(gpt_parts[i].name, name) == 0)
            return &gpt_parts[i];
    }
    return 0;
}
static void gpt_name_to_ascii(const uint8_t *name, char *out, int max)
{
    int p = 0;
    for (int i = 0; i < 36 && p < max - 1; i++) {
        uint8_t lo = name[i * 2];
        uint8_t hi = name[i * 2 + 1];
        if (lo == 0 && hi == 0)
            break;
        out[p++] = (hi == 0 && lo >= 0x20 && lo < 0x7f) ? (char)lo : '?';
    }
    out[p] = '\0';
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd_le64(const uint8_t *p)
{
    return (uint64_t)rd_le32(p) | ((uint64_t)rd_le32(p + 4) << 32);
}

static void print_mbr(const uint8_t *mbr)
{
    if (mbr[510] != 0x55 || mbr[511] != 0xaa) {
        log_printf("MBR: no 55AA at 510\n");
        return;
    }
    for (int i = 0; i < 4; i++) {
        const uint8_t *e = mbr + 446 + i * 16;
        uint8_t type = e[4];
        if (!type)
            continue;
        uint32_t lba = rd_le32(e + 8);
        uint32_t cnt = rd_le32(e + 12);
        log_printf("MBR p%d type=%02x lba=%u cnt=%u\n", i + 1, type, lba, cnt);
    }
}

static void print_gpt(uint32_t sector_size)
{
    uint8_t hdr[512];
    if (emmc_read_block(1, hdr) != 0) {
        log_printf("GPT: cannot read LBA1\n");
        return;
    }
    if (memcmp(hdr, "EFI PART", 8) != 0) {
        log_printf("GPT: signature missing\n");
        return;
    }
    uint64_t entry_lba = rd_le64(hdr + 72);
    uint32_t num_entries = rd_le32(hdr + 80);
    uint32_t entry_size = rd_le32(hdr + 84);
    log_printf("GPT entries=%u size=%u lba=%u\n", num_entries, entry_size,
               (uint32_t)entry_lba);
    if (entry_size != 128 || num_entries > 128) {
        log_printf("GPT: unsupported geometry\n");
        return;
    }
    int shown = 0;
    gpt_part_count = 0;
    uint8_t sec[512];
    uint32_t cached_lba = 0xffffffffu;
    for (uint32_t i = 0; i < num_entries; i++) {
        uint32_t byte_off = i * entry_size;
        uint32_t lba = (uint32_t)entry_lba + byte_off / sector_size;
        uint32_t off = byte_off % sector_size;
        if (lba != cached_lba) {
            if (emmc_read_block(lba, sec) != 0) {
                log_printf("GPT: read fail at %u\n", lba);
                return;
            }
            cached_lba = lba;
        }
        const uint8_t *e = sec + off;
        int nonzero = 0;
        for (int k = 0; k < 16; k++)
            if (e[k]) { nonzero = 1; break; }
        if (!nonzero)
            continue;
        char name[40];
        gpt_name_to_ascii(e + 56, name, sizeof(name));
        uint64_t first = rd_le64(e + 32);
        uint64_t last = rd_le64(e + 40);
        log_printf("p%u %s %u..%u\n", i + 1, name,
                   (uint32_t)first, (uint32_t)last);
        if (gpt_part_count < 64) {
            strncpy(gpt_parts[gpt_part_count].name, name, 15);
            gpt_parts[gpt_part_count].name[15] = '\0';
            gpt_parts[gpt_part_count].first = (uint32_t)first;
            gpt_parts[gpt_part_count].last = (uint32_t)last;
            gpt_part_count++;
        }
        shown++;
        if (shown >= 64) {
            log_printf("GPT: ... more entries\n");
            break;
        }
    }
}

void emmc_demo(void)
{
    log_mark("M2 eMMC init start");
    if (emmc_init() != 0) {
        log_printf("eMMC init failed\n");
        return;
    }
    uint8_t sec[512];
    if (emmc_read_block(0, sec) != 0) {
        log_printf("eMMC read LBA0 failed\n");
        return;
    }
    log_printf("LBA0 %02x%02x%02x%02x sig=%02x%02x\n",
               sec[0], sec[1], sec[2], sec[3], sec[510], sec[511]);
    print_mbr(sec);
    print_gpt(512);

    /* Verify real partition contents with an 8-block CMD18 read. */
    static uint8_t rbuf[8 * 512] __attribute__((aligned(512)));
    const struct gpt_part *kp = find_part("KERNEL");
    if (kp) {
        if (emmc_read_blocks(kp->first, 8, rbuf) == 0) {
            if (memcmp(rbuf, "ANDROID!", 8) == 0)
                log_printf("KERNEL hdr ANDROID! ksize=%u\n",
                           rd_le32(rbuf + 8));
            else
                log_printf("KERNEL hdr %02x %02x %02x %02x\n",
                           rbuf[0], rbuf[1], rbuf[2], rbuf[3]);
        } else {
            log_printf("KERNEL multi read failed\n");
        }
    } else {
        log_printf("KERNEL partition not found\n");
    }

    const struct gpt_part *sp = find_part("SYSTEM");
    if (sp) {
        if (emmc_read_blocks(sp->first, 8, rbuf) == 0) {
            const uint8_t *sb = rbuf + 1024 + 56;
            uint16_t magic = (uint16_t)(sb[0] | (sb[1] << 8));
            log_printf("SYSTEM ext magic=%04x\n", magic);
            if (magic == 0xef53) {
                uint32_t blocks = rd_le32(rbuf + 1024 + 4);
                uint32_t log_bs = rd_le32(rbuf + 1024 + 24);
                uint32_t bs = 1024u << (log_bs > 6 ? 6 : log_bs);
                log_printf("ext4 blocks=%u bs=%u\n", blocks, bs);
            }
        } else {
            log_printf("SYSTEM multi read failed\n");
        }
    } else {
        log_printf("SYSTEM partition not found\n");
    }

    /* Non-destructive write/read-back test on the last sector of CACHE:
     * save original, write pattern, verify, restore, verify. */
    const struct gpt_part *cp = find_part("CACHE");
    if (cp) {
        static uint8_t orig[512], pat[512], back[512];
        uint32_t test_lba = cp->last;
        if (emmc_read_block(test_lba, orig) == 0) {
            for (int i = 0; i < 512; i++)
                pat[i] = (uint8_t)(i * 37 + 0x5a);
            memcpy(pat, "J3BOOT-WR-TEST!!", 16);
            int wok = emmc_write_block(test_lba, pat);
            int rok = emmc_read_block(test_lba, back);
            int match = (rok == 0) && (memcmp(back, pat, 512) == 0);
            log_printf("CACHE wr=%d rd=%d %s lba=%u\n",
                       wok == 0, rok == 0, match ? "PASS" : "FAIL", test_lba);
            int w2 = emmc_write_block(test_lba, orig);
            int r2 = emmc_read_block(test_lba, back);
            int restored = (r2 == 0) && (memcmp(back, orig, 512) == 0);
            log_printf("CACHE restore %s\n",
                       (w2 == 0 && restored) ? "PASS" : "FAIL");
        } else {
            log_printf("CACHE test read failed\n");
        }
    } else {
        log_printf("CACHE partition not found\n");
    }
    log_mark("M2 eMMC demo done");
}
