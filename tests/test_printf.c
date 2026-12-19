/* Host-side test for the freestanding formatter used by the console. */
#include <stdio.h>
#include <string.h>
#include "printf.h"

static int failures;

static void expect(const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL: got [%s] want [%s]\n", got, want);
        failures++;
    }
}

int main(void)
{
    char b[256];

    ksnprintf(b, sizeof(b),
              "%s %d %u %08x %X %c %% %llu", "abc", -42, 4000000000u,
              0x1au, 0xbeefu, 'Z', (unsigned long long)1234567890123ull);
    expect(b, "abc -42 4000000000 0000001a BEEF Z % 1234567890123");

    ksnprintf(b, sizeof(b), "%8s|%-8s|%05d|%p", "hi", "hi", 42,
              (void *)0x80008000u);
    expect(b, "      hi|hi      |00042|0x80008000");

    ksnprintf(b, 5, "abcdefgh");
    expect(b, "abcd");

    /* 64-bit decimal and hex */
    ksnprintf(b, sizeof(b), "%llx %lld", 0x123456789abcdef0ull,
              -9000000000000ll);
    expect(b, "123456789abcdef0 -9000000000000");

    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("test_printf: all checks passed\n");
    return 0;
}
