#ifndef J3_LOG_H
#define J3_LOG_H

#include <stdint.h>

/*
 * Persistent boot log layout at J3_LOG_BASE (0x9ff00000), readable from a
 * recovery shell with dd if=/dev/mem bs=1 skip=... or from a RAM dump.
 */
#define J3_RAMLOG_MAGIC   0x474c334au  /* "J3LG" little-endian */
#define J3_RAMLOG_VERSION 1u
#define J3_RAMLOG_HDR_SIZE 64u

struct j3_ramlog_hdr {
    uint32_t magic;
    uint32_t version;
    uint32_t ring_size;
    uint32_t write_pos;   /* total bytes ever written (monotonic) */
    uint32_t restarts;    /* incremented on each boot that keeps the log */
    uint32_t last_exc;    /* exception type of last crash, 0 if none */
    uint32_t reserved[10];
};

void log_init(void);
int log_is_ready(void);
void log_set_last_exc(uint32_t type);
void log_puts(const char *s);
void log_printf(const char *fmt, ...);
void log_mark(const char *what);

#endif /* J3_LOG_H */
