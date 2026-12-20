/*
 * Framebuffer text console for the J3 XNU shim (SC9830 DISPC0 OSD).
 * Compiled into the .drv region and called through function pointers from
 * shim.c (the core shim and .drv are >16 MiB apart, outside Thumb BL range).
 *
 * The framebuffer is mapped by XNU's ml_io_map(0x9eb74000, 720*1280*4) and
 * passed to fbcon_attach(); 8x8 glyphs are scaled 2x as in j3boot.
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
static uint32_t cur_col, cur_row;

void fbcon_attach(uint32_t *va)
{
    fb = (volatile uint32_t *)va;
    cur_col = 0;
    cur_row = 0;
    if (!fb)
        return;
    /* clear to black */
    uint32_t n = FB_W * FB_H;
    for (uint32_t i = 0; i < n; i++)
        fb[i] = 0xff000000u;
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

static void scroll_up(void)
{
    uint32_t content_h = (ROWS - 1u) * CELL_H;
    uint32_t words = content_h * FB_W;
    uint32_t shift = CELL_H * FB_W;
    uint32_t top = MARGIN_Y * FB_W;
    volatile uint32_t *dst = fb + top;
    volatile uint32_t *src = dst + shift;
    for (uint32_t i = 0; i < words; i++)
        dst[i] = src[i];
    uint32_t y0 = MARGIN_Y + content_h;
    for (uint32_t gy = 0; gy < CELL_H; gy++) {
        volatile uint32_t *p = fb + (y0 + gy) * FB_W;
        for (uint32_t gx = 0; gx < FB_W; gx++)
            p[gx] = 0xff000000u;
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
            scroll_up();
            cur_row = ROWS - 1;
        }
        return;
    }
    if (c == '\b') {
        if (cur_col)
            cur_col--;
        clear_cell(cur_col, cur_row);
        return;
    }
    draw_glyph(cur_col, cur_row, c);
    cur_col++;
    if (cur_col >= COLS) {
        cur_col = 0;
        cur_row++;
        if (cur_row >= ROWS) {
            scroll_up();
            cur_row = ROWS - 1;
        }
    }
}
