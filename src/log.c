/*
 * Dual log output: framebuffer console (live, for the user with no UART)
 * and a ring buffer in reserved DRAM at 0x9ff00000 that survives a warm
 * reset for post-mortem inspection from TWRP.
 */
#include "log.h"
#include "soc.h"
#include "console/fbcon.h"
#include "lib/printf.h"
#include "lib/string.h"

#define RAMLOG_DATA_SIZE (J3_LOG_SIZE - J3_RAMLOG_HDR_SIZE)

static volatile struct j3_ramlog_hdr *hdr =
    (volatile struct j3_ramlog_hdr *)(uintptr_t)J3_LOG_BASE;
static volatile char *ring =
    (volatile char *)(uintptr_t)(J3_LOG_BASE + J3_RAMLOG_HDR_SIZE);

void log_init(void)
{
    if (hdr->magic != J3_RAMLOG_MAGIC || hdr->version != J3_RAMLOG_VERSION ||
        hdr->ring_size != RAMLOG_DATA_SIZE) {
        hdr->magic = 0;
        hdr->version = J3_RAMLOG_VERSION;
        hdr->ring_size = RAMLOG_DATA_SIZE;
        hdr->write_pos = 0;
        hdr->restarts = 0;
        hdr->last_exc = 0;
        for (uint32_t i = 0; i < RAMLOG_DATA_SIZE; i++)
            ring[i] = 0;
        dsb();
        hdr->magic = J3_RAMLOG_MAGIC;
    } else {
        hdr->restarts++;
    }
}

int log_is_ready(void)
{
    return hdr->magic == J3_RAMLOG_MAGIC &&
           hdr->version == J3_RAMLOG_VERSION &&
           hdr->ring_size == RAMLOG_DATA_SIZE;
}

void log_set_last_exc(uint32_t type)
{
    if (log_is_ready())
        hdr->last_exc = type;
}

static void ramlog_putc(char c)
{
    uint32_t pos = hdr->write_pos % RAMLOG_DATA_SIZE;
    ring[pos] = c;
    hdr->write_pos++;
    if ((hdr->write_pos % 256u) == 0)
        dsb();
}

void log_puts(const char *s)
{
    while (*s) {
        fbcon_putc(*s);
        if (log_is_ready())
            ramlog_putc(*s);
        s++;
    }
}

void log_printf(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = kvsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if ((size_t)n >= sizeof(buf))
        n = (int)sizeof(buf) - 1;
    for (int i = 0; i < n; i++) {
        fbcon_putc(buf[i]);
        if (log_is_ready())
            ramlog_putc(buf[i]);
    }
}

void log_mark(const char *what)
{
    log_printf("[MARK] %s\n", what);
}
