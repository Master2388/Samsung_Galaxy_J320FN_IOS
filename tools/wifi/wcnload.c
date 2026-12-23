/* Wi-Fi chip (SC2331), step 2, from TWRP: load the first small program (/tmp/fdl.bin, not in this repo) over the serial
 * line, then ask for the chip number over SDIO (/dev/download of TWRP's kernel).  Always powers off again.
 * Step 3a: with /tmp/fw.bin present, the main firmware follows over SDIO.  
 * Step 3b: with /tmp/rf.bin present (rfpack.py), the radio settings follow, but only after the kernel has logged the chip's
 * ready signal: Samsung's start_calibration waits for it without a limit.
 * Built like wcnhello.c.  Frames: 7e, command, length, data, CRC-16/0x1021, 7e; numbers high byte first. */
#define ON  0x7a01u
#define OFF 0x7a02u
#define RST 0x7a03u
typedef unsigned char u8;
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
#define CLOSE(f)   sc(6, f, 0, 0)
#define IOCTL(f,c,a) sc(54, f, (long)(c), (long)(a))
static void ms(int n) { long t[2] = { n / 1000, n % 1000 * 1000000L }; sc(162, (long)t, 0, 0); }
static void say(const char *s) { int n = 0; while (s[n]) n++; WRITE(1, s, n); }
static void hex(unsigned v, int d) { char c; while (d--) { c = "0123456789abcdef"[v >> (4 * d) & 15u]; WRITE(1, &c, 1); } }
static void dump(const u8 *b, int n) { int i; for (i = 0; i < n; i++) { hex(b[i], 2); say(" "); } }

struct termios { unsigned iflag, oflag, cflag, lflag; u8 line, cc[19]; };
static u8 fdl[0x2000], out[0x900], in[256];
static int tty, pw;

static void finish(const char *why, int code)
{
    say(why);
    say("\noff "); hex((unsigned)IOCTL(pw, OFF, 0), 8); say("\n");
    EXIT(code);
}

static unsigned crc(const u8 *b, int n)
{
    unsigned c = 0, i;
    while (n--)
        for (c ^= (unsigned)*b++ << 8, i = 0; i < 8; i++)
            c = (c << 1 ^ (c & 0x8000u ? 0x1021u : 0)) & 0xffffu;
    return c;
}

static void put(int f, const u8 *b, int n)
{
    int tries = 0;
    while (n > 0 && tries < 2000) {
        long k = WRITE(f, b, n);
        if (k > 0) { b += k; n -= (int)k; tries = 0; } else { tries++; ms(1); }
    }
}

static void send(unsigned cmd, const u8 *d, int n)
{
    static u8 raw[0x410];
    int i, o = 0;
    unsigned c;
    raw[0] = 0; raw[1] = (u8)cmd; raw[2] = (u8)(n >> 8); raw[3] = (u8)n;
    for (i = 0; i < n; i++) raw[4 + i] = d[i];
    c = crc(raw, n + 4);
    raw[n + 4] = (u8)(c >> 8); raw[n + 5] = (u8)c;
    out[o++] = 0x7e;
    for (i = 0; i < n + 6; i++) {
        if (raw[i] == 0x7d || raw[i] == 0x7e) { out[o++] = 0x7d; out[o++] = raw[i] ^ 0x20; }
        else out[o++] = raw[i];
    }
    out[o++] = 0x7e;
    put(tty, out, o);
}

/* One frame without its 7e marks; -1 = none in time.  Bytes before the frame are printed. */
static int frame(int limit_ms)
{
    int n = 0, open = 0, esc = 0;
    u8 c;
    while (limit_ms > 0) {
        if (READ(tty, &c, 1) != 1) { ms(1); limit_ms--; continue; }
        if (c == 0x7e) { if (open && n) return n; open = 1; continue; }
        if (!open) { say("("); hex(c, 2); say(") "); continue; }
        if (c == 0x7d) { esc = 1; continue; }
        if (n < (int)sizeof(in)) in[n++] = esc ? c ^ 0x20 : c;
        esc = 0;
    }
    return -1;
}

static void ask(const char *name, unsigned cmd, const u8 *d, int n, int quiet)
{
    int k;
    send(cmd, d, n);
    k = frame(1500);
    if (!quiet || k != 6 || in[1] != 0x80) { say(name); say(": "); if (k > 0) dump(in, k); else say("no answer"); say("\n"); }
    if (k != 6 || in[0] || in[1] != 0x80 || crc(in, 6)) finish("not acknowledged", 4);
}

/* SDIO packet, numbers low byte first: length, command, checksum of the data, checksum of these three, data */
static u8 pkt[8 + 0x20000];
static unsigned fold(const u8 *b, int n)
{
    unsigned t = 0;
    int i;
    for (i = 0; i < n; i += 2) t += b[i] | (unsigned)b[i + 1] << 8;
    while (t >> 16) t = (t & 0xffffu) + (t >> 16);
    return ~t & 0xffffu;
}
static void le(u8 *p, unsigned v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }

/* the data is in pkt + 8 already */
static void sdio(int f, const char *name, unsigned cmd, int n)
{
    int k = 0, i;
    if (!n) { for (i = 0; i < 4; i++) pkt[8 + i] = 0; n = 4; }
    le(pkt, (unsigned)n);
    le(pkt + 2, cmd == 2 ? 2u | (unsigned)n >> 16 << 8 : cmd);
    le(pkt + 4, cmd == 2 ? 0 : fold(pkt + 8, n));
    le(pkt + 6, fold(pkt, 6));
    i = (int)WRITE(f, pkt, n + 8);
    if (i != n + 8) { say(name); CLOSE(f); finish(": write failed", 7); }
    for (i = 0; k <= 0 && i < 2000; i++) { k = (int)READ(f, in, sizeof(in)); if (k <= 0) ms(1); }
    say(name); say(": "); if (k > 0) dump(in, k > 16 ? 16 : k); else say("no answer"); say("\n");
    if (k != 6 || in[0] || in[1] != 0x80) { CLOSE(f); finish("not acknowledged", 8); }
}

static int ready(void)
{
    static char log[0x20000];
    static const char want[] = "marlinwake_irq_handler:end";
    int n = (int)sc(103, 3, (long)log, sizeof(log)), i, k;      /* the kernel's log, without clearing it */
    for (i = 0; i + (int)sizeof(want) < n; i++) {
        for (k = 0; want[k] && log[i + k] == want[k]; k++) ;
        if (!want[k]) return 1;
    }
    return 0;
}

static void settings(int f)
{
    int rf = (int)OPEN("/tmp/rf.bin", 0), i;
    if (rf < 0) return;
    if (READ(rf, pkt, 0x2000) != 4096) { say("rf.bin: wrong length\n"); return; }
    for (i = 0; i < 30 && !ready(); i++) ms(100);
    if (i == 30) { say("no ready signal, settings not sent\n"); return; }
    say("ready\n");
    say("start "); hex((unsigned)WRITE(f, "start_calibration", 17), 8);
    say(" settings "); hex((unsigned)WRITE(f, pkt, 4096), 8);
    say(" end "); hex((unsigned)WRITE(f, "end_calibration", 15), 8); say("\n");
}

static void firmware(int f, int fw)
{
    static const u8 at[8] = { 0, 0x10, 0, 0, 0, 0x0c, 0, 0 };     /* address 0x100000, length 0xc0000 */
    int part, i, n, k, total = 0;
    for (i = 0; i < 8; i++) pkt[8 + i] = at[i];
    sdio(f, "fw start", 1, 8);
    for (part = 0; part < 6; part++) {
        for (n = 0; n < 0x20000 && (k = (int)READ(fw, pkt + 8 + n, 0x20000 - n)) > 0; n += k) ;
        total += n;
        for (; n < 0x20000; n++) pkt[8 + n] = 0;
        sdio(f, "fw data", 2, 0x20000);
    }
    if (total != 661552) { CLOSE(f); finish("fw.bin: wrong length", 9); }
    sdio(f, "fw end", 3, 0);
    for (i = 0; i < 4; i++) pkt[8 + i] = at[i];
    sdio(f, "fw run", 4, 4);
    settings(f);
    say("running, 5 s\n");
    for (i = 0; i < 500; i++) {
        k = (int)READ(f, in, sizeof(in));
        if (k > 0) { say("chip says: "); dump(in, k > 64 ? 64 : k); say("\n"); }
        ms(10);
    }
}

void _start(void)
{
    static const u8 hello[3] = { 0x7e, 0x7e, 0x7e }, start[8] = { 0x80, 0, 0, 0, 0, 0, 0x20, 0 };
    /* SDIO: length 4, command 12 (chip number), checksum of nothing, checksum of these three, four empty bytes */
    static const u8 chip[12] = { 4, 0, 12, 0, 0xff, 0xff, 0xef, 0xff, 0, 0, 0, 0 };
    struct termios t = { 0, 0, 0x1002u | 0x30u | 0x80u | 0x800u, 0, 0, { 0 } };
    int f = (int)OPEN("/tmp/fdl.bin", 0), n, i;
    n = f < 0 ? -1 : (int)READ(f, fdl, sizeof(fdl));
    if (n != 7288) { say("fdl.bin missing\n"); EXIT(1); }
    pw = (int)OPEN("/dev/power_ctl", 2);
    tty = (int)OPEN("/dev/ttyS0", 2 | 0400 | 04000);
    if (pw < 0 || tty < 0 || IOCTL(tty, 0x5402, &t) < 0) { say("cannot open\n"); EXIT(2); }
    IOCTL(pw, ON, 0);
    IOCTL(pw, RST, 0);
    ms(100);
    for (n = -1, i = 0; n < 0 && i < 40; i++) { put(tty, hello, 3); n = frame(50); }
    if (n < 0) finish("no version", 3);
    say("\nversion: "); dump(in, n); say(" \""); 
    for (i = 0; i < n; i++) if (in[i] >= 32 && in[i] < 127) WRITE(1, &in[i], 1);
    say("\"\n");
    ms(20); while (READ(tty, in, sizeof(in)) > 0) ;
    ask("connect", 0, 0, 0, 0);
    ask("start", 1, start, 8, 0);
    for (i = 0; i < 0x2000; i += 0x400) ask("data", 2, fdl + i, 0x400, 1);
    say("data: 8 parts sent\n");
    ask("end", 3, 0, 0, 0);
    ask("run", 4, start, 4, 0);
    f = (int)OPEN("/dev/download", 2);
    if (f < 0) finish("download: cannot open", 5);
    WRITE(f, chip, 12);
    for (n = 0, i = 0; n <= 0 && i < 2000; i++) { n = (int)READ(f, in, sizeof(in)); if (n <= 0) ms(1); }
    say("chip number: "); if (n > 0) dump(in, n > 16 ? 16 : n); else say("no answer");
    say("\n");
    i = (int)OPEN("/tmp/fw.bin", 0);
    if (n >= 4 && !in[0] && in[1] == 0x23 && in[2] == 0x31 && i >= 0)
        firmware(f, i);
    CLOSE(f);
    finish("", n > 0 ? 0 : 6);
}
