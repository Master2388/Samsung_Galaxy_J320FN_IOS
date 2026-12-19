/*
 * Framebuffer text console for the 720x1280 AMOLED panel.
 *
 * The Samsung bootloader leaves the S6E8AA5X01 panel and DSI link running
 * for its splash screen; we take over the DISPC OSD window (see
 * drivers/dispc.c) and draw straight into the reserved framebuffer at
 * 0x9eb74000.  8x8 glyphs are scaled 2x to 16x16 pixels.
 */
#include "fbcon.h"
#include "font8x8.h"
#include "../soc.h"
#include "../lib/string.h"

#define FB_PIXELS       ((volatile uint32_t *)(uintptr_t)J3_FB0_BASE)
#define GLYPH_SCALE     2u
#define CHAR_WIDTH      (8u * GLYPH_SCALE)   /* 16 px */
#define CHAR_HEIGHT     (8u * GLYPH_SCALE)   /* 16 px */
#define CELL_WIDTH      18u
#define CELL_HEIGHT     20u
#define MARGIN_X        14u
#define MARGIN_Y        14u
#define COLS            ((J3_FB_WIDTH - 2u * MARGIN_X) / CELL_WIDTH)
#define ROWS            ((J3_FB_HEIGHT - 2u * MARGIN_Y) / CELL_HEIGHT)

static uint32_t con_col;
static uint32_t con_row;
static uint32_t con_fg = FBCON_WHITE;
static uint32_t con_bg = FBCON_BLACK;

void fbcon_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     uint32_t color)
{
    if (x >= J3_FB_WIDTH || y >= J3_FB_HEIGHT)
        return;
    if (x + w > J3_FB_WIDTH)
        w = J3_FB_WIDTH - x;
    if (y + h > J3_FB_HEIGHT)
        h = J3_FB_HEIGHT - y;
    for (uint32_t row = 0; row < h; row++) {
        volatile uint32_t *p = FB_PIXELS + (y + row) * J3_FB_WIDTH + x;
        for (uint32_t col = 0; col < w; col++)
            p[col] = color;
    }
}

void fbcon_init(void)
{
    con_fg = FBCON_WHITE;
    con_bg = FBCON_BLACK;
    fbcon_clear();
}

void fbcon_clear(void)
{
    fbcon_fill_rect(0, 0, J3_FB_WIDTH, J3_FB_HEIGHT, con_bg);
    con_col = 0;
    con_row = 0;
}

void fbcon_set_color(uint32_t fg, uint32_t bg)
{
    con_fg = fg;
    con_bg = bg;
}

static void fbcon_clear_cell(uint32_t col, uint32_t row)
{
    uint32_t x = MARGIN_X + col * CELL_WIDTH;
    uint32_t y = MARGIN_Y + row * CELL_HEIGHT;
    /* only the glyph cell, not the inter-character gap */
    for (uint32_t gy = 0; gy < CHAR_HEIGHT; gy++) {
        volatile uint32_t *p = FB_PIXELS + (y + gy) * J3_FB_WIDTH + x;
        for (uint32_t gx = 0; gx < CHAR_WIDTH; gx++)
            p[gx] = con_bg;
    }
}

static void fbcon_draw_glyph(uint32_t col, uint32_t row, char ch)
{
    uint32_t x = MARGIN_X + col * CELL_WIDTH;
    uint32_t y = MARGIN_Y + row * CELL_HEIGHT;

    if (ch < 0x20 || ch > 0x7e)
        ch = '?';
    const uint8_t *glyph = j3_font8x8[(int)ch - 0x20];

    for (uint32_t gy = 0; gy < 8; gy++) {
        uint8_t bits = glyph[gy];
        for (uint32_t gx = 0; gx < 8; gx++) {
            uint32_t color = (bits & (1u << gx)) ? con_fg : con_bg;
            for (uint32_t sy = 0; sy < GLYPH_SCALE; sy++) {
                volatile uint32_t *p = FB_PIXELS +
                    (y + gy * GLYPH_SCALE + sy) * J3_FB_WIDTH +
                    x + gx * GLYPH_SCALE;
                p[0] = color;
                p[1] = color;
            }
        }
    }
}

static void fbcon_scroll(void)
{
    uint32_t content_h = (ROWS - 1) * CELL_HEIGHT;
    uint32_t row_bytes = J3_FB_WIDTH * sizeof(uint32_t);
    volatile uint8_t *fb = (volatile uint8_t *)(uintptr_t)J3_FB0_BASE;
    uint32_t top = MARGIN_Y * row_bytes;
    uint32_t move = content_h * row_bytes;

    memmove((void *)(uintptr_t)(J3_FB0_BASE + top),
            (const void *)(uintptr_t)(J3_FB0_BASE + top + CELL_HEIGHT * row_bytes),
            move);
    for (uint32_t r = 0; r < CELL_HEIGHT; r++) {
        volatile uint32_t *p = FB_PIXELS +
            (MARGIN_Y + content_h + r) * J3_FB_WIDTH;
        for (uint32_t c = 0; c < J3_FB_WIDTH; c++)
            p[c] = con_bg;
    }
    (void)fb;
}

void fbcon_putc(char c)
{
    if (c == '\r') {
        con_col = 0;
        return;
    }
    if (c == '\n') {
        con_col = 0;
        con_row++;
        if (con_row >= ROWS) {
            fbcon_scroll();
            con_row = ROWS - 1;
        }
        return;
    }
    if (c == '\b') {
        if (con_col > 0)
            con_col--;
        fbcon_clear_cell(con_col, con_row);
        return;
    }
    fbcon_draw_glyph(con_col, con_row, c);
    con_col++;
    if (con_col >= COLS) {
        con_col = 0;
        con_row++;
        if (con_row >= ROWS) {
            fbcon_scroll();
            con_row = ROWS - 1;
        }
    }
}

void fbcon_puts(const char *s)
{
    while (*s)
        fbcon_putc(*s++);
}

void fbcon_write(const char *s, size_t n)
{
    while (n--)
        fbcon_putc(*s++);
}
