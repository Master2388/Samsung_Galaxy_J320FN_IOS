/* Sound test for TWRP: uses Samsung's own sound driver in TWRP's kernel (card "sprdphone").  Lives in /tmp only.
 *   sndtest list                      names, ranges and values of all controls; changes nothing
 *   sndtest accepts                   which formats and buffer sizes the playback device takes; makes no sound
 *   sndtest play "name=value" ...     sets the controls, plays a quiet 1 kHz tone for one second, prints the registers seen while it
 *                                     played, puts the controls back
 * arm-none-eabi-gcc -marm -mcpu=cortex-a7 -mfloat-abi=soft -Os -nostdlib -static -ffreestanding -Ttext=0x10000 ... -lgcc */
typedef unsigned int u32;
static long sc(long n, long a, long b, long c, long d, long e, long f)
{
    register long r7 __asm__("r7") = n, r0 __asm__("r0") = a, r1 __asm__("r1") = b, r2 __asm__("r2") = c, r3 __asm__("r3") = d,
        r4 __asm__("r4") = e, r5 __asm__("r5") = f;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5) : "memory");
    return r0;
}
#define EXIT(c)      sc(1, c, 0, 0, 0, 0, 0)
#define READ(f,b,n)  sc(3, f, (long)(b), n, 0, 0, 0)
#define WRITE(f,b,n) sc(4, f, (long)(b), n, 0, 0, 0)
#define OPEN(p,f)    sc(5, (long)(p), f, 0, 0, 0, 0)
#define CLOSE(f)     sc(6, f, 0, 0, 0, 0, 0)
#define ALARM(s)     sc(27, s, 0, 0, 0, 0, 0)
#define IOCTL(f,c,a) sc(54, f, (long)(c), (long)(a), 0, 0, 0)
void *memset(void *d, int c, unsigned n) { char *p = d; while (n--) *p++ = (char)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { char *p = d; const char *q = s; while (n--) *p++ = *q++; return d; }
static void say(const char *s) { int n = 0; while (s[n]) n++; WRITE(1, s, n); }
static void dec(long v) { char b[12]; int i = 12; unsigned long u = v < 0 ? -v : v; do b[--i] = '0' + u % 10; while (u /= 10); if (v < 0) b[--i] = '-'; WRITE(1, b + i, 12 - i); }
static void hex(u32 v) { char b[8]; int i; for (i = 0; i < 8; i++) b[i] = "0123456789abcdef"[v >> (28 - 4 * i) & 15u]; WRITE(1, b, 8); }

struct id { u32 numid, iface, dev, sub; char name[44]; u32 index; };
struct list { u32 offset, space, used, count; struct id *ids; char res[50]; };
struct info { struct id id; u32 type, access, count, owner; union { struct { long min, max, step; } i; struct { u32 items, item; char name[64]; } e; long long pad[16]; } v; char res[64]; };
struct value { struct id id; u32 indirect; union { long i[128]; long long pad[64]; } v; char res[128]; };
struct xfer { long result; const void *buf; unsigned long frames; };
struct range { u32 min, max, flags; };
struct hw { u32 flags; u32 mask[3][8], mres[5][8]; struct range iv[12], ires[9]; u32 rmask, cmask, info, msbits, num, den; unsigned long fifo; char res[64]; };
_Static_assert(sizeof(struct list) == 72 && sizeof(struct info) == 272 && sizeof(struct value) == 712 && sizeof(struct hw) == 604, "sizes");
#define C_LIST  0xc0485510u
#define C_INFO  0xc1105511u
#define C_READ  0xc2c85512u
#define C_WRITE 0xc2c85513u
#define P_HW    0xc25c4111u
#define P_PREP  0x4140u
#define P_DROP  0x4143u
#define P_WRITE 0x400c4150u
/* the card number changes from start to start: /proc/asound/sprdphone is a link to "cardN" */
static char pcmdev[] = "/dev/snd/pcmC2D0p", ctldev[] = "/dev/snd/controlC2";
static struct id ids[400];
static struct list ls;
static const short wave[441] = { 0,28,57,85,114,142,171,199,227,256,284,312,340,368,396,424,452,480,507,535,562,590,617,644,671,697,724,751,777,803,829,855,881,906,931,957,981,1006,1031,1055,1079,1103,1127,1150,1173,1196,1219,1241,1264,1286,1307,1329,1350,1371,1391,1412,1432,1451,1471,1490,1509,1528,1546,1564,1581,1599,1616,1632,1648,1664,1680,1695,1710,1725,1739,1753,1767,1780,1793,1805,1817,1829,1840,1851,1862,1872,1882,1891,1900,1909,1917,1925,1933,1940,1947,1953,1959,1964,1970,1974,1979,1983,1986,1989,1992,1994,1996,1998,1999,2000,2000,2000,1999,1998,1997,1995,1993,1991,1988,1984,1981,1977,1972,1967,1962,1956,1950,1943,1936,1929,1921,1913,1905,1896,1887,1877,1867,1856,1846,1835,1823,1811,1799,1786,1773,1760,1746,1732,1718,1703,1688,1672,1656,1640,1624,1607,1590,1573,1555,1537,1518,1500,1481,1461,1442,1422,1402,1381,1360,1339,1318,1296,1275,1253,1230,1208,1185,1162,1138,1115,1091,1067,1043,1018,994,969,944,919,893,868,842,816,790,764,737,711,684,657,630,603,576,549,521,494,466,438,410,382,354,326,298,270,242,213,185,157,128,100,71,43,14,-14,-43,-71,-100,-128,-157,-185,-213,-242,-270,-298,-326,-354,-382,-410,-438,-466,-494,-521,-549,-576,-603,-630,-657,-684,-711,-737,-764,-790,-816,-842,-868,-893,-919,-944,-969,-994,-1018,-1043,-1067,-1091,-1115,-1138,-1162,-1185,-1208,-1230,-1253,-1275,-1296,-1318,-1339,-1360,-1381,-1402,-1422,-1442,-1461,-1481,-1500,-1518,-1537,-1555,-1573,-1590,-1607,-1624,-1640,-1656,-1672,-1688,-1703,-1718,-1732,-1746,-1760,-1773,-1786,-1799,-1811,-1823,-1835,-1846,-1856,-1867,-1877,-1887,-1896,-1905,-1913,-1921,-1929,-1936,-1943,-1950,-1956,-1962,-1967,-1972,-1977,-1981,-1984,-1988,-1991,-1993,-1995,-1997,-1998,-1999,-2000,-2000,-2000,-1999,-1998,-1996,-1994,-1992,-1989,-1986,-1983,-1979,-1974,-1970,-1964,-1959,-1953,-1947,-1940,-1933,-1925,-1917,-1909,-1900,-1891,-1882,-1872,-1862,-1851,-1840,-1829,-1817,-1805,-1793,-1780,-1767,-1753,-1739,-1725,-1710,-1695,-1680,-1664,-1648,-1632,-1616,-1599,-1581,-1564,-1546,-1528,-1509,-1490,-1471,-1451,-1432,-1412,-1391,-1371,-1350,-1329,-1307,-1286,-1264,-1241,-1219,-1196,-1173,-1150,-1127,-1103,-1079,-1055,-1031,-1006,-981,-957,-931,-906,-881,-855,-829,-803,-777,-751,-724,-697,-671,-644,-617,-590,-562,-535,-507,-480,-452,-424,-396,-368,-340,-312,-284,-256,-227,-199,-171,-142,-114,-85,-57,-28 };
static short pcm[1280 * 2];
static char text[1][24000];
static int len[1];
static u32 vbc[64];

static int find(const char *a, int n)
{
    u32 i; int k;
    for (i = 0; i < ls.used; i++) {
        for (k = 0; k < n && ids[i].name[k] == a[k]; k++) ;
        if (k == n && !ids[i].name[k])
            return (int)i;
    }
    return -1;
}

static void list(int ctl)
{
    static struct info in; static struct value v;
    u32 i, k;
    for (i = 0; i < ls.used; i++) {
        memset(&in, 0, sizeof(in)); in.id.numid = ids[i].numid;
        memset(&v, 0, sizeof(v)); v.id.numid = ids[i].numid;
        if (IOCTL(ctl, C_INFO, &in) < 0) continue;
        dec(ids[i].numid); say(" "); say(ids[i].name); say(" type "); dec(in.type);
        if (in.type == 1 || in.type == 2) { say(" range "); dec(in.v.i.min); say(".."); dec(in.v.i.max); }
        if (in.type == 3) for (k = 0; k < in.v.e.items && k < 12; k++) {
            static struct info e; memset(&e, 0, sizeof(e)); e.id.numid = ids[i].numid; e.v.e.item = k;
            if (IOCTL(ctl, C_INFO, &e) >= 0) { say(k ? "|" : " ["); say(e.v.e.name); }
        }
        if (in.type >= 1 && in.type <= 3 && IOCTL(ctl, C_READ, &v) >= 0) { say(" = "); dec(v.v.i[0]); }
        say("\n");
    }
}

/* what the playback device accepts; bit k of how sets one more condition */
static struct hw h;
static long accepts(int f, u32 how)
{
    static const char *const names[12] = { "sample bits", "frame bits", "channels", "rate", "period time", "period size", "period bytes",
        "periods", "buffer time", "buffer size", "buffer bytes", "tick" };
    int i; long r;
    memset(&h, 0, sizeof(h));
    for (i = 0; i < 24; i++) h.mask[i / 8][i % 8] = ~0u;
    for (i = 0; i < 12; i++) h.iv[i].max = ~0u;
#define IS(p, x) (h.iv[p - 8].min = h.iv[p - 8].max = (x), h.iv[p - 8].flags = 4u)
    if (how & 1u) { memset(h.mask[0], 0, 32); h.mask[0][0] = 1u << 3; }     /* interleaved */
    if (how & 2u) { memset(h.mask[1], 0, 32); h.mask[1][0] = 1u << 2; }     /* 16 bit */
    if (how & 4u) IS(10, 2);
    if (how & 8u) IS(11, 44100);
    h.rmask = ~0u; h.info = ~0u;
    r = IOCTL(f, 0xc25c4110u, &h);
    say("how "); dec((long)how); say(": "); dec(r);
    if (r >= 0) {
        say(" access "); hex(h.mask[0][0]); say(" format "); hex(h.mask[1][0]);
        for (i = 2; i < 11; i++) { say(", "); say(names[i]); say(" "); dec((long)h.iv[i].min); say(".."); dec((long)h.iv[i].max); }
    }
    say("\n");
    return r;
}

static void slurp(const char *p, int k)
{
    int f = (int)OPEN(p, 0); long n;
    if (f < 0) return;
    while (len[k] < (int)sizeof(text[0]) - 1 && (n = READ(f, text[k] + len[k], sizeof(text[0]) - 1 - len[k])) > 0) len[k] += n;
    CLOSE(f);
}

static int play(int ctl, int argc, char **argv)
{
    static struct value old[24], v;
    struct xfer x; int i, k, n, f, set = 0, bad = 0, mem, level = 1; long val, r = 0; u32 at = 0;
    f = (int)OPEN(pcmdev, 1);
    if (f < 0) { say("no playback device "); dec(f); say("\n"); return 1; }
    for (i = 0; i < argc && i < 24 && !bad; i++) {
        /* level=1..4: peak 2000 (24 dB below full) to 8000 (12 dB below); never louder, to spare the speaker */
        if (argv[i][0] == 'l' && argv[i][1] == 'e' && argv[i][5] == '=') {
            level = argv[i][6] - '0';
            if (level < 1 || level > 4 || argv[i][7]) { say("level is 1 to 4\n"); bad = 1; }
            continue;
        }
        for (n = 0; argv[i][n] && argv[i][n] != '='; n++) ;
        k = argv[i][n] ? find(argv[i], n) : -1;
        for (val = 0, n++; k >= 0 && argv[i][n]; n++) val = val * 10 + argv[i][n] - '0';
        if (k < 0) { say("unknown: "); say(argv[i]); say("\n"); bad = 1; break; }
        memset(&old[set], 0, sizeof(v)); old[set].id.numid = ids[k].numid;
        if (IOCTL(ctl, C_READ, &old[set]) < 0) { bad = 1; break; }
        memcpy(&v, &old[set], sizeof(v)); v.v.i[0] = val; set++;
        r = IOCTL(ctl, C_WRITE, &v);
        if (r < -4095) r = 0;           /* not an error number: Samsung's daclspkl_set forgets its return value */
        if (r < 0) { say("not set: "); say(argv[i]); say(" "); dec(r); say("\n"); bad = 1; }
    }
    if (!bad) {
        memset(&h, 0, sizeof(h));
        h.mask[0][0] = 1u << 3; h.mask[1][0] = 1u << 2; h.mask[2][0] = 1u;      /* interleaved, 16 bit */
        for (i = 0; i < 12; i++) h.iv[i].max = ~0u;
        IS(8, 16); IS(9, 32); IS(10, 2); IS(11, 44100); IS(13, 1280); IS(15, 4);
        h.rmask = ~0u; h.info = ~0u;
        r = IOCTL(f, P_HW, &h);
        if (r >= 0) r = IOCTL(f, P_PREP, 0);
        say("prepared "); dec(r); say("\n");
        for (k = 0; k < 35 && r >= 0; k++) {            /* 35 x 29 ms */
            for (i = 0; i < 1280; i++, at = (at + 10u) % 441u) {
                int s = level * wave[at] * (k == 0 ? i : k == 34 ? 1280 - i : 1280) / 1280;     /* no click at the ends */
                pcm[2 * i] = pcm[2 * i + 1] = (short)s;
            }
            x.result = 0; x.buf = pcm; x.frames = 1280;
            r = IOCTL(f, P_WRITE, &x);
            if (k == 10 && r >= 0) {
                slurp("/proc/asound/sprdphone/sprd-codec", 0);
                mem = (int)OPEN("/dev/mem", 0);
                if (mem >= 0) {
                    long m = sc(192, 0, 4096, 1, 1, mem, 0x40020);
                    if (!(m < 0 && m > -4096)) for (i = 4; i < 64; i++) vbc[i] = ((volatile u32 *)m)[i];    /* not the data inputs */
                    CLOSE(mem);
                }
            }
            /* Never read /proc/asound/sprdphone/aud-glb: Samsung's code frees its memory wrongly, which corrupted TWRP's kernel and
             * restarted the phone (25 December). */
        }
        say("played "); dec(k); say(" of 35, last "); dec(r); say("\n");
        { long t[2] = { 0, 128000000L }; sc(162, (long)t, 0, 0, 0, 0, 0); }
        IOCTL(f, P_DROP, 0);
    }
    CLOSE(f);
    while (set--) if (IOCTL(ctl, C_WRITE, &old[set]) < 0) say("one control not put back\n");
    WRITE(1, text[0], len[0]);
    say("mixer 0x40020000\n");
    for (i = 4; i < 64; i++) { hex(vbc[i]); say((i & 7) == 7 ? "\n" : " "); }
    return bad || r < 0;
}

void go(long *sp)
{
    int argc = (int)sp[0], ctl, r = 2; char **argv = (char **)(sp + 1);
    ALARM(12);                          /* never hang: the kernel ends us and closes everything */
    {
        char l[8] = { 0 };
        if (sc(85, (long)"/proc/asound/sprdphone", (long)l, 7, 0, 0, 0) != 5 || l[0] != 'c' || l[4] < '0' || l[4] > '9') { say("no card sprdphone\n"); EXIT(1); }
        pcmdev[13] = ctldev[17] = l[4];
    }
    ctl = (int)OPEN(ctldev, 2);
    ls.space = 400; ls.ids = ids;
    if (ctl < 0 || IOCTL(ctl, C_LIST, &ls) < 0) { say("no sound card\n"); EXIT(1); }
    if (argc > 1 && argv[1][0] == 'l') { list(ctl); r = 0; }
    else if (argc > 1 && argv[1][0] == 'a') {
        int f = (int)OPEN(pcmdev, 1); u32 k;
        for (k = 0; k < 16; k = k * 2 + 1) (void)accepts(f, k);
        CLOSE(f); r = 0;
    }
    else if (argc > 2 && argv[1][0] == 'p') r = play(ctl, argc - 2, argv + 2);
    EXIT(r);
}
__asm__(".globl _start\n_start: mov r0, sp\n bic sp, sp, #7\n bl go\n");
