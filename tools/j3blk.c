/* j3blk: 4 KiB blocks at any position of a big partition, for TWRP on the phone.  TWRP's BusyBox dd counts bytes in
 * 32 bits: past 4 GiB it silently reads and writes the wrong place.
 *   j3blk r DEVICE BLOCK COUNT [BLOCK COUNT ...]  > data
 *   j3blk w DEVICE BLOCK COUNT  < data
 * No C library: Linux ARM system calls. */
typedef unsigned int u32;
static long sys(long n, long a, long b, long c, long d, long e)
{
    register long r7 __asm__("r7") = n, r0 __asm__("r0") = a, r1 __asm__("r1") = b, r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d, r4 __asm__("r4") = e;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2), "r"(r3), "r"(r4) : "memory", "cc");
    return r0;
}
static char buf[1 << 16] __attribute__((aligned(4096)));

static int num(const char *s, u32 *v)
{
    for (*v = 0; *s >= '0' && *s <= '9'; s++)
        *v = *v * 10u + (u32)(*s - '0');
    return *s;
}
static int copy(int in, int out, u32 blocks)
{
    while (blocks) {
        u32 want = blocks > 16u ? sizeof(buf) : blocks << 12, have = 0, put = 0;
        long k;
        for (; have < want; have += (u32)k)
            if ((k = sys(3, in, (long)(buf + have), (long)(want - have), 0, 0)) <= 0)
                return 1;
        for (; put < want; put += (u32)k)
            if ((k = sys(4, out, (long)(buf + put), (long)(want - put), 0, 0)) <= 0)
                return 1;
        blocks -= want >> 12;
    }
    return 0;
}
__attribute__((used)) static int run(long *sp)
{
    char **v = (char **)(sp + 1);
    int n = (int)sp[0], i, w, fd;
    if (n < 5 || !(n & 1) || ((w = v[1][0] == 'w') && n != 5))
        return 2;
    fd = (int)sys(5, (long)v[2], w ? 1 : 0, 0, 0, 0);
    if (fd < 0)
        return 3;
    for (i = 3; i < n; i += 2) {
        u32 b, c;
        long long at = -1;
        if (num(v[i], &b) || num(v[i + 1], &c))
            return 2;
        if (sys(140, fd, (long)(b >> 20), (long)(b << 12), (long)&at, 0) || at != (long long)b << 12)   /* _llseek */
            return 4;
        if (w ? copy(0, fd, c) : copy(fd, 1, c))
            return 5;
    }
    return w && sys(118, fd, 0, 0, 0, 0) ? 6 : 0;                                                       /* fsync */
}
__attribute__((naked, used)) void _start(void)
{
    __asm__ volatile("mov r0, sp\n bic sp, sp, #7\n bl run\n mov r7, #1\n svc 0");
}
