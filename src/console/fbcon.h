#ifndef J3_FBCON_H
#define J3_FBCON_H

#include <stddef.h>
#include <stdint.h>

/* Pixel format used by DISPC OSD in 32-bit ABGR + RB-swap mode. */
#define FBCON_BLACK   0xff000000u
#define FBCON_WHITE   0xffffffffu
#define FBCON_GREEN   0xff00ff66u
#define FBCON_RED     0xffff2222u
#define FBCON_YELLOW  0xffffff00u
#define FBCON_CYAN    0xff00ffffu
#define FBCON_BLUE    0xff3366ffu
#define FBCON_GRAY    0xff808080u
#define FBCON_ORANGE  0xffff9900u
#define FBCON_MAGENTA 0xffff00ffu

void fbcon_init(void);
void fbcon_clear(void);
void fbcon_set_color(uint32_t fg, uint32_t bg);
void fbcon_putc(char c);
void fbcon_puts(const char *s);
void fbcon_write(const char *s, size_t n);
void fbcon_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     uint32_t color);

#endif /* J3_FBCON_H */
