/* Wi-Fi passwords when iOS's keychain does not take them, and what stops a join (j3wifid.c; tests/wifipass_test.c).
 * Settings saves a new password in the keychain and wifid reads it from there.  In Run 199 wifid gave up at once and the
 * keychain was not written.  Settings therefore also hands the password to wifid through a socket that only the user "mobile"
 * and root can use, and both keep it in memory.  It is used only when the keychain fails, and is gone after a restart.
 * Nothing here writes a password, its length or a network's name to a log. */
typedef unsigned char u8;
#define PASS_N   8u
#define ACC_MAX  128u
#define KEY_MAX  64u
#define MAIL_MAX (3u + ACC_MAX + KEY_MAX)

struct pass { u8 acc_len, key_len, acc[ACC_MAX], key[KEY_MAX]; };
struct passes { struct pass p[PASS_N]; unsigned next; };

static struct pass *pass_find(struct passes *t, const u8 *acc, unsigned n)
{
    unsigned i, k;
    for (i = 0; i < PASS_N; i++) {
        if (!n || t->p[i].acc_len != n)
            continue;
        for (k = 0; k < n && t->p[i].acc[k] == acc[k]; k++)
            ;
        if (k == n)
            return &t->p[i];
    }
    return 0;
}

/* no key = forget it */
static int pass_put(struct passes *t, const u8 *acc, unsigned n, const u8 *key, unsigned kn)
{
    struct pass *p = pass_find(t, acc, n);
    unsigned i;
    if (!n || n > ACC_MAX || kn > KEY_MAX)
        return 0;
    if (!kn) {
        if (p) {
            volatile u8 *b = (volatile u8 *)p;
            for (i = 0; i < sizeof(*p); i++)
                b[i] = 0;
        }
        return 1;
    }
    if (!p)
        p = &t->p[t->next++ % PASS_N];
    p->acc_len = (u8)n;
    p->key_len = (u8)kn;
    for (i = 0; i < n; i++)
        p->acc[i] = acc[i];
    for (i = 0; i < kn; i++)
        p->key[i] = key[i];
    return 1;
}

/* one message from Settings to wifid: 1, lengths, name, key */
static unsigned mail_pack(u8 *m, const u8 *acc, unsigned n, const u8 *key, unsigned kn)
{
    unsigned i;
    if (!n || n > ACC_MAX || kn > KEY_MAX)
        return 0;
    m[0] = 1;
    m[1] = (u8)n;
    m[2] = (u8)kn;
    for (i = 0; i < n; i++)
        m[3 + i] = acc[i];
    for (i = 0; i < kn; i++)
        m[3 + n + i] = key[i];
    return 3 + n + kn;
}
static int mail_take(struct passes *t, const u8 *m, unsigned len)
{
    if (len < 4 || m[0] != 1 || m[1] > ACC_MAX || m[2] > KEY_MAX || len != 3u + m[1] + m[2])
        return 0;
    return pass_put(t, m + 3, m[1], m + 3 + m[1], m[2]);
}

/* one of wifid's messages: its own text and whole numbers.  Objects (names of networks, passwords) become "@"; a C string is
 * shown only if text() knows it as part of the program itself. */
static unsigned show(char *o, unsigned max, const char *f, __builtin_va_list ap, const char *(*text)(const char *))
{
    unsigned n = 0, v, i, wide;
    const char *s;
    if (max < 16)
        return 0;
    for (; *f && n + 14 < max; f++) {
        if (*f != '%') {
            o[n++] = *f == '\n' ? ' ' : *f;
            continue;
        }
        wide = 0;
        for (f++; (*f >= '0' && *f <= '9') || *f == '.' || *f == '-' || *f == '+' || *f == ' ' || *f == '#' || *f == 'l' || *f == 'h' ||
                  *f == 'z' || *f == 'q' || *f == '*'; f++) {
            wide += *f == 'l' ? 1 : *f == 'q' ? 2 : 0;
            if (*f == '*')
                (void)__builtin_va_arg(ap, int);
        }
        switch (*f) {
        case '%': o[n++] = '%'; continue;
        case '@': (void)__builtin_va_arg(ap, void *); o[n++] = '@'; continue;
        case 'p': (void)__builtin_va_arg(ap, void *); o[n++] = 'p'; continue;
        case 'f': case 'g': case 'e': case 'F': (void)__builtin_va_arg(ap, double); o[n++] = 'f'; continue;
        case 's':
            s = text(__builtin_va_arg(ap, const char *));
            for (i = 0; s && s[i] && i < 60 && n + 14 < max; i++)
                o[n++] = s[i];
            if (!s)
                o[n++] = '?';
            continue;
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'c': case 'o':
            v = wide > 1 ? (unsigned)__builtin_va_arg(ap, unsigned long long) : __builtin_va_arg(ap, unsigned);
            if ((*f == 'd' || *f == 'i') && (int)v < 0) {
                o[n++] = '-';
                v = 0u - v;
            }
            {
                char b[10];
                for (i = 0; i < 10 && (v || !i); v /= 10)
                    b[i++] = (char)('0' + v % 10);
                while (i)
                    o[n++] = b[--i];
            }
            continue;
        }
        break;                          /* unknown: the rest of the arguments cannot be trusted */
    }
    o[n++] = '\n';
    o[n] = 0;
    return n;
}

/* Lead a program's or library's calls of the named functions to us: change its table of outside functions (32-bit Mach-O).
 * AT(x) = memory at address x.  Returns how many entries were changed. */
#ifndef AT
#define AT(x) ((void *)(unsigned long)(x))
#endif
struct lead { const char *name; unsigned to; };
static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}
static unsigned lead(unsigned head, const struct lead *w, unsigned wn)
{
    const unsigned *h = AT(head), *c;
    unsigned at, i, k, j, slide = 0, link = 0, sym = 0, str = 0, ind = 0, nind = 0, nsym = 0, done = 0, have = 0;
    if (h[0] != 0xfeedfaceu)
        return 0;
    for (i = 0, at = head + 28; i < h[4]; i++, at += c[1]) {
        c = AT(at);
        if (c[0] == 1 && same((const char *)(c + 2), "__TEXT"))
            slide = head - c[6];
        if (c[0] == 1 && same((const char *)(c + 2), "__LINKEDIT"))
            link = c[6] - c[8], have |= 1;
        if (c[0] == 2)
            sym = c[2], nsym = c[3], str = c[4], have |= 2;
        if (c[0] == 11)
            ind = c[14], nind = c[15], have |= 4;
    }
    if (have != 7)
        return 0;
    link += slide;
    for (i = 0, at = head + 28; i < h[4]; i++, at += c[1]) {
        c = AT(at);
        for (k = 0; c[0] == 1 && k < c[12]; k++) {
            const unsigned *s = (const unsigned *)AT(at + 56 + 68 * k), kind = s[14] & 0xffu;
            if (kind != 6 && kind != 7)
                continue;
            for (j = 0; j < s[9] / 4 && s[15] + j < nind; j++) {
                unsigned idx = *(const unsigned *)AT(link + ind + 4 * (s[15] + j)), q;
                const char *nm;
                if (idx >= nsym)        /* local or absolute */
                    continue;
                nm = AT(link + str + *(const unsigned *)AT(link + sym + 12 * idx));
                for (q = 0; q < wn; q++)
                    if (w[q].to && same(nm, w[q].name)) {
                        *(unsigned *)AT(s[8] + slide + 4 * j) = w[q].to;
                        done++;
                    }
            }
        }
    }
    return done;
}
