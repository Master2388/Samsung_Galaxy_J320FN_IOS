/* Wi-Fi chip (SC2331), step 1, from TWRP: power it on, say hello on its serial line, power it off.
 * Uses Samsung's own switch in TWRP's kernel (drivers/misc/sprd_dwnload/sprd_power_ctl.c).  Lives in /tmp only.
 *   arm-none-eabi-gcc -marm -mcpu=cortex-a7 -mfloat-abi=soft -Os -nostdlib -static -ffreestanding -Ttext=0x10000 */
#define ON  0x7a01u
#define OFF 0x7a02u
#define RST 0x7a03u
static long sc(long n, long a, long b, long c)
{
    register long r7 __asm__("r7") = n, r0 __asm__("r0") = a, r1 __asm__("r1") = b, r2 __asm__("r2") = c;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory");
    return r0;
}
#define EXIT(c)    sc(1, c, 0, 0)
#define READ(f,b,n)  sc(3, f, (long)(b), n)
#define WRITE(f,b,n) sc(4, f, (long)(b), n)
#define OPEN(p,f)  sc(5, (long)(p), f, 0)
#define IOCTL(f,c,a) sc(54, f, (long)(c), (long)(a))
static void ms(int n) { long t[2] = { 0, n * 1000000L }; sc(162, (long)t, 0, 0); }
static void say(const char *s) { int n = 0; while (s[n]) n++; WRITE(1, s, n); }
static void hex(unsigned v, int d) { char c; while (d--) { c = "0123456789abcdef"[v >> (4 * d) & 15u]; WRITE(1, &c, 1); } }

struct termios { unsigned iflag, oflag, cflag, lflag; unsigned char line, cc[19]; };

static int listen(int tty, int rounds, const char *hello, int len)
{
    unsigned char b[64];
    int got = 0, i, n;
    while (rounds-- && got < 512) {
        if (hello)
            WRITE(tty, hello, len);
        ms(20);
        n = (int)READ(tty, b, sizeof(b));
        for (i = 0; i < n; i++) { hex(b[i], 2); say(" "); }
        if (n > 0) got += n;
        else if (got) break;            /* the answer is over */
    }
    return got;
}

void _start(void)
{
    static const char hello[] = { 0x7e };
    struct termios t = { 0, 0, 0x1002u | 0x30u | 0x80u | 0x800u, 0, 0, { 0 } };    /* 115200 8N1, raw */
    int pw = (int)OPEN("/dev/power_ctl", 2), tty, n;
    if (pw < 0) { say("power_ctl: cannot open\n"); EXIT(1); }
    tty = (int)OPEN("/dev/ttyS0", 2 | 0400 | 04000);    /* no controlling terminal, do not block */
    if (tty < 0 || IOCTL(tty, 0x5402, &t) < 0) { say("ttyS0: cannot open\n"); EXIT(2); }
    say("before power: "); n = listen(tty, 5, hello, 1); hex(n, 3); say(" bytes\n");
    say("on "); hex((unsigned)IOCTL(pw, ON, 0), 8);
    say(" reset "); hex((unsigned)IOCTL(pw, RST, 0), 8);
    say("\nhello: "); n = listen(tty, 150, hello, 1); hex(n, 3); say(" bytes\n");
    say("off "); hex((unsigned)IOCTL(pw, OFF, 0), 8); say("\n");
    EXIT(n ? 0 : 3);
}
