/*
 * Framebuffer text console for the J3 XNU shim (SC9830 DISPC0 OSD).
 * Compiled into the .drv region and called through function pointers from
 * shim.c (the core shim and .drv are >16 MiB apart, outside Thumb BL range).
 *
 * The framebuffer is mapped by XNU's ml_io_map(0x9eb74000, 720*1280*4) and
 * passed to fbcon_attach(); 8x8 glyphs are scaled 2x as in j3boot.
 *
 * Reading back the strongly-ordered framebuffer for terminal scrolling was
 * extremely slow (and let the 100 ms FIQ sampler starve the CPU), so the
 * console never scrolls: when the 61 rows are full, the next printable
 * character clears the screen and starts again at the top.  The last screen
 * therefore always shows the newest up-to-61 text rows from the top.
 */
#include <stdint.h>
#include "font8x8.h"

#define FB_W 720u
#define FB_H 1280u
#define CELL_W 18u
#define CELL_H 20u
#define MARGIN_X 14u
#define MARGIN_Y 14u
#define COLS ((FB_W - 2u * MARGIN_X) / CELL_W)
#define ROWS 61u /* leave y>=1234 free for FIQ status strip */

static volatile uint32_t *fb;
static uint32_t cur_col, cur_row, pending_clear;

static void clear_screen(void)
{
    uint32_t n = FB_W * FB_H;
    for (uint32_t i = 0; i < n; i++)
        fb[i] = 0xff000000u;
}

void fbcon_attach(uint32_t *va)
{
    fb = (volatile uint32_t *)va;
    cur_col = 0;
    cur_row = 0;
    pending_clear = 0;
    if (!fb)
        return;
    clear_screen();
}

static void clear_cell(uint32_t col, uint32_t row)
{
    uint32_t x = MARGIN_X + col * CELL_W;
    uint32_t y = MARGIN_Y + row * CELL_H;
    for (uint32_t gy = 0; gy < 16u; gy++) {
        volatile uint32_t *p = fb + (y + gy) * FB_W + x;
        for (uint32_t gx = 0; gx < 16u; gx++)
            p[gx] = 0xff000000u;
    }
}

static void draw_glyph(uint32_t col, uint32_t row, char ch)
{
    uint32_t x = MARGIN_X + col * CELL_W;
    uint32_t y = MARGIN_Y + row * CELL_H;
    if (ch < 0x20 || ch > 0x7e)
        ch = '?';
    const uint8_t *g = j3_font8x8[(int)ch - 0x20];
    for (uint32_t gy = 0; gy < 8u; gy++) {
        uint8_t bits = g[gy];
        for (uint32_t gx = 0; gx < 8u; gx++) {
            uint32_t color = (bits & (1u << gx)) ? 0xffe0e0e0u : 0xff000000u;
            for (uint32_t sy = 0; sy < 2u; sy++) {
                volatile uint32_t *p = fb + (y + gy * 2u + sy) * FB_W +
                                       x + gx * 2u;
                p[0] = color;
                p[1] = color;
            }
        }
    }
}

void fbcon_putc(char c)
{
    if (!fb)
        return;
    if (c == '\r') {
        cur_col = 0;
        return;
    }
    if (c == '\n') {
        cur_col = 0;
        cur_row++;
        if (cur_row >= ROWS) {
            pending_clear = 1;
            cur_row = 0;
        }
        return;
    }
    if (c == '\b') {
        if (pending_clear)
            return;
        if (cur_col)
            cur_col--;
        clear_cell(cur_col, cur_row);
        return;
    }
    if (pending_clear) {
        clear_screen();
        pending_clear = 0;
        cur_col = 0;
        cur_row = 0;
    }
    draw_glyph(cur_col, cur_row, c);
    cur_col++;
    if (cur_col >= COLS) {
        cur_col = 0;
        cur_row++;
        if (cur_row >= ROWS) {
            pending_clear = 1;
            cur_row = 0;
        }
    }
}

/* Debug snapshot for the eMMC-checkpoint dump (Run 57 diagnostics). */
void fb_debug_state(uint32_t *out)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < 95u * 8u; i++)
        sum = (sum * 33u) + j3_font8x8[i >> 3][i & 7u];
    out[0] = (uint32_t)(uintptr_t)fb;
    out[1] = cur_col;
    out[2] = cur_row;
    out[3] = pending_clear;
    out[4] = sum;
    if (fb) {
        out[5] = fb[0];
        out[6] = fb[600u * 720u];
        out[7] = fb[600u * 720u + 719u];
        out[8] = fb[1268u * 720u + 100u];
    } else {
        out[5] = out[6] = out[7] = out[8] = 0;
    }
    uint32_t nb = 0, bad = 0, psum = 0;
    if (fb) {
        for (uint32_t r = 0; r < ROWS; r += 2u) {
            for (uint32_t c = 0; c < COLS; c += 2u) {
                uint32_t w = fb[(MARGIN_Y + r * CELL_H + 8u) * FB_W +
                                MARGIN_X + c * CELL_W + 8u];
                psum = psum * 33u + w;
                if (w != 0xff000000u)
                    nb++;
                if (w != 0xff000000u && w != 0xffe0e0e0u &&
                    w != 0xff00ff00u)
                    bad++;
            }
        }
    }
    out[9] = nb;
    out[10] = bad;
    out[11] = psum;
    out[12] = 0;
}
