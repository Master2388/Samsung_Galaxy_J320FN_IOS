/*
 * Small freestanding printf formatter used for both the on-screen console
 * and the persistent RAM log.
 *
 * Supported: %c %s %d %i %u %x %X %p %%, flags '-' and '0', field width,
 * and length modifiers l / ll / z (32-bit values on this ABI; ll consumes a
 * 64-bit value).
 */
#include "printf.h"
#include "string.h"

struct out {
    char *buf;
    size_t size;
    size_t pos;
};

static void out_char(struct out *o, char c)
{
    if (o->pos + 1 < o->size)
        o->buf[o->pos] = c;
    o->pos++;
}

static void out_pad(struct out *o, char c, int count)
{
    while (count-- > 0)
        out_char(o, c);
}

static void out_str(struct out *o, const char *s, int width, int left_align)
{
    int len = (int)strlen(s);
    if (!left_align)
        out_pad(o, ' ', width - len);
    for (int i = 0; i < len; i++)
        out_char(o, s[i]);
    if (left_align)
        out_pad(o, ' ', width - len);
}

static int format_uint(char *tmp, uint64_t v, unsigned base, int upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char rev[32];
    int n = 0;
    if (v == 0) {
        rev[n++] = '0';
    } else {
        while (v) {
            rev[n++] = digits[v % base];
            v /= base;
        }
    }
    for (int i = 0; i < n; i++)
        tmp[i] = rev[n - 1 - i];
    tmp[n] = '\0';
    return n;
}

int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    struct out o = { buf, size, 0 };

    while (*fmt) {
        if (*fmt != '%') {
            out_char(&o, *fmt++);
            continue;
        }
        fmt++;

        int left_align = 0, zero_pad = 0;
        for (;;) {
            if (*fmt == '-') {
                left_align = 1;
                fmt++;
            } else if (*fmt == '0') {
                zero_pad = 1;
                fmt++;
            } else {
                break;
            }
        }
        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        int is_long64 = 0;
        if (*fmt == 'l') {
            fmt++;
            if (*fmt == 'l') {
                is_long64 = 1;
                fmt++;
            }
        } else if (*fmt == 'z') {
            fmt++;
        }

        char c = *fmt++;
        char tmp[40];
        int len;
        switch (c) {
        case '%':
            out_char(&o, '%');
            break;
        case 'c': {
            char ch = (char)va_arg(ap, int);
            if (!left_align)
                out_pad(&o, ' ', width - 1);
            out_char(&o, ch);
            if (left_align)
                out_pad(&o, ' ', width - 1);
            break;
        }
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            out_str(&o, s, width, left_align);
            break;
        }
        case 'd':
        case 'i': {
            int64_t v = is_long64 ? va_arg(ap, int64_t) : (int64_t)va_arg(ap, int32_t);
            int neg = v < 0;
            uint64_t uv = neg ? (uint64_t)(-v) : (uint64_t)v;
            len = format_uint(tmp, uv, 10, 0);
            if (neg) {
                memmove(tmp + 1, tmp, (size_t)len + 1);
                tmp[0] = '-';
                len++;
            }
            if (!left_align) {
                if (zero_pad)
                    out_pad(&o, '0', width - len);
                else
                    out_pad(&o, ' ', width - len);
            }
            for (int i = 0; i < len; i++)
                out_char(&o, tmp[i]);
            if (left_align)
                out_pad(&o, ' ', width - len);
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            uint64_t v = is_long64 ? va_arg(ap, uint64_t)
                                   : (uint64_t)va_arg(ap, uint32_t);
            unsigned base = (c == 'u') ? 10u : 16u;
            len = format_uint(tmp, v, base, c == 'X');
            if (!left_align) {
                if (zero_pad)
                    out_pad(&o, '0', width - len);
                else
                    out_pad(&o, ' ', width - len);
            }
            for (int i = 0; i < len; i++)
                out_char(&o, tmp[i]);
            if (left_align)
                out_pad(&o, ' ', width - len);
            break;
        }
        case 'p': {
            uint32_t v = (uint32_t)(uintptr_t)va_arg(ap, void *);
            tmp[0] = '0';
            tmp[1] = 'x';
            len = 2 + format_uint(tmp + 2, v, 16, 0);
            out_str(&o, tmp, width, left_align);
            break;
        }
        default:
            out_char(&o, '%');
            if (c)
                out_char(&o, c);
            break;
        }
    }

    if (size) {
        if (o.pos < size)
            buf[o.pos] = '\0';
        else
            buf[size - 1] = '\0';
    }
    return (int)o.pos;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = kvsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
