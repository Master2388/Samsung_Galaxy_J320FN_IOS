/* Host test of tools/iosbin/wifipass.h: keeping and handing over passwords, and that messages show no names. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../tools/iosbin/wifipass.h"

static const char own[] = "function";
static const char *text(const char *s) { return s == own ? s : 0; }
static unsigned say(char *o, unsigned max, const char *f, ...)
{
    va_list ap;
    unsigned n;
    va_start(ap, f);
    n = show(o, max, f, ap, text);
    va_end(ap);
    return n;
}

int main(void)
{
    static struct passes t;
    u8 m[MAIL_MAX + 1], acc[ACC_MAX + 1], key[KEY_MAX + 1];
    unsigned i, n;
    char o[260];
    memset(acc, 'a', sizeof(acc));
    memset(key, 'k', sizeof(key));
    assert(!pass_find(&t, acc, 0) && !pass_find(&t, acc, 4));
    assert(pass_put(&t, acc, 4, key, 8) && pass_find(&t, acc, 4)->key_len == 8 && !pass_find(&t, acc, 5));
    assert(pass_put(&t, acc, 4, key, 64) && t.next == 1 && pass_find(&t, acc, 4)->key_len == 64);     /* replaced, not added */
    assert(!pass_put(&t, acc, 4, key, 65) && !pass_put(&t, acc, 129, key, 8) && !pass_put(&t, acc, 0, key, 8));
    assert(pass_put(&t, acc, 4, 0, 0) && !pass_find(&t, acc, 4));
    for (i = 0; i < sizeof(t.p[0]); i++)
        assert(!((u8 *)&t.p[0])[i]);                            /* really wiped */
    for (i = 1; i <= 20; i++)                                   /* the oldest go first */
        assert(pass_put(&t, acc, i, key, 8));
    assert(!pass_find(&t, acc, 12) && pass_find(&t, acc, 13) && pass_find(&t, acc, 20));
    memset(&t, 0, sizeof(t));
    n = mail_pack(m, acc, ACC_MAX, key, KEY_MAX);
    assert(n == MAIL_MAX && mail_take(&t, m, n) && pass_find(&t, acc, ACC_MAX)->key_len == KEY_MAX);
    assert(!mail_take(&t, m, n - 1) && !mail_take(&t, m, n + 1) && !mail_take(&t, m, 3));
    assert(!mail_pack(m, acc, 129, key, 8) && !mail_pack(m, acc, 4, key, 65));
    n = mail_pack(m, acc, ACC_MAX, 0, 0);
    assert(n == 3 + ACC_MAX && mail_take(&t, m, n) && !pass_find(&t, acc, ACC_MAX));
    for (i = 0; i < 200000; i++) {
        unsigned k, l = (unsigned)rand() % (MAIL_MAX + 1);
        u8 *b = malloc(l ? l : 1);
        for (k = 0; k < l; k++)
            b[k] = (u8)(k == 0 ? 1 : rand() % 70);
        (void)mail_take(&t, b, l);
        free(b);
    }
    say(o, sizeof(o), "WiFi:[%f]: %s:[%@] Error result %d \n", 1.5, own, "Secret", -25300);
    assert(!strcmp(o, "WiFi:[f]: function:[@] Error result -25300  \n"));
    say(o, sizeof(o), "%s %5.2lf %% %p %lu %llu %x", "Secret", 2.0, o, 7ul, 9ull, 255);
    assert(!strcmp(o, "? f % p 7 9 255\n"));
    say(o, sizeof(o), "%.*s end %d", 3, "Secret", 4);
    assert(!strcmp(o, "? end 4\n"));
    for (i = 0; i < 60; i++) {
        memset(o, 1, sizeof(o));
        n = say(o, i, "%s%s%d%d%d and more text", own, own, -2147483647, 2147483647, 5);
        assert(n < (i ? i : 1) && o[i] == 1);
    }
    puts("wifipass OK");
    return 0;
}
