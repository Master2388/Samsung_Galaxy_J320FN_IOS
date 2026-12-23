/*
 * j3gltest: draws with OpenGL ES through iOS's own OpenGLES.framework and our graphics driver, checks
 * the pixels, measures the speed and shows a turning cube at the bottom of the screen for two minutes.
 *
 * Started once by launchd.  Waits for the kernel to offer the graphics chip (tools/xnushim_j3/mali.c).
 * Every step is written to the log before it is tried.  iOS itself keeps drawing without the chip.
 */
#include <stdint.h>
#include <stddef.h>

typedef uint32_t GLenum, GLuint, GLbitfield;
typedef int32_t GLint, GLsizei;
extern int snprintf(char *b, size_t n, const char *f, ...);
extern size_t strlen(const char *s);
extern void *memcpy(void *d, const void *s, size_t n), *memset(void *d, int c, size_t n);
extern void *malloc(size_t n), *dlopen(const char *p, int m), *dlsym(void *h, const char *s);
extern const char *dlerror(void);
extern int open(const char *p, int f, ...), close(int fd), fsync(int fd), usleep(uint32_t us);
extern long write(int fd, const void *b, size_t n);
extern uint64_t mach_absolute_time(void);
extern unsigned alarm(unsigned s);
extern void _exit(int c);
struct sigact { void (*fn)(int, void *, void *); uint32_t mask; int flags; };
extern int sigaction(int sig, const struct sigact *a, struct sigact *old);
struct altstack { void *sp; size_t size; int flags; };
extern int sigaltstack(const struct altstack *a, struct altstack *old);
struct dlinfo { const char *file; void *base; const char *name; void *addr; };
extern int dladdr(const void *a, struct dlinfo *i);
extern uint32_t mach_task_self_;
extern const uint32_t kIOMasterPortDefault;
extern void *IOServiceMatching(const char *n);
extern uint32_t IOServiceGetMatchingService(uint32_t p, void *m);
extern int IOServiceOpen(uint32_t s, uint32_t t, uint32_t type, uint32_t *c);
extern int IOConnectMapMemory(uint32_t c, uint32_t t, uint32_t task, uintptr_t *a, size_t *n, uint32_t o);
extern int IOConnectCallScalarMethod(uint32_t c, uint32_t s, const uint64_t *i, uint32_t in, uint64_t *o, uint32_t *on);
extern int IOConnectCallStructMethod(uint32_t c, uint32_t s, const void *i, size_t in, void *o, size_t *on);

#define W 360
#define H 360
#define SECONDS(t) ((uint32_t)((t) >> 15))           /* the clock runs at 32768 Hz */

static int logfd = -1;
static void say(const char *s)
{
    write(logfd, s, strlen(s));
    write(logfd, "\n", 1);
    fsync(logfd);
}
#define SAY(...) do { char b_[200]; snprintf(b_, sizeof(b_), __VA_ARGS__); say(b_); } while (0)
/* A crash, or a step that takes more than a minute: where was the program? */
static volatile int step;
static uint32_t conn;
static void place(const char *what, uint32_t a)
{
    struct dlinfo d = {0};
    const char *n = "?", *p;
    if (dladdr((void *)(uintptr_t)a, &d) && d.file)
        for (n = p = d.file; *p; p++)
            if (*p == '/')
                n = p + 1;
    SAY("  %s %08x = %s + %x (%s)", what, a, n, d.base ? a - (uint32_t)(uintptr_t)d.base : 0, d.name ? d.name : "");
}
static void trouble(int sig, void *info, void *uc)
{
    static int looks;
    /* ucontext: pointer to the registers at +28: fault status and address, then r0-r12, sp, lr, pc */
    const uint32_t *m = *(const uint32_t **)((char *)uc + 28), *r = m + 3, *f = (const uint32_t *)(uintptr_t)r[7];
    char b[48];
    size_t z = 0;
    (void)info;
    SAY("%s: signal %d in step %d, fault address %08x status %x, look %d",
        sig == 14 ? "SLOW" : "CRASH", sig, step, m[2], m[1], ++looks);
    snprintf(b, sizeof(b), "GL %d %s %d", step, sig == 14 ? "SLOW" : "CRASH signal", sig == 14 ? looks : sig);
    IOConnectCallStructMethod(conn, 6, b, strlen(b) + 1, NULL, &z);
    for (int i = 0; i < 13; i += 4)
        SAY("  r%d: %08x %08x %08x %08x", i, r[i], i < 12 ? r[i + 1] : r[13], i < 12 ? r[i + 2] : r[14], i < 12 ? r[i + 3] : r[15]);
    place("pc", r[15]);
    place("lr", r[14]);
    for (int i = 0; i < 24 && (uintptr_t)f > r[13] && (uintptr_t)f < r[13] + 0x100000 && !((uintptr_t)f & 3); i++) {
        const uint32_t *next = (const uint32_t *)(uintptr_t)f[0];
        place("from", f[1]);
        if (next <= f)
            break;
        f = next;
    }
    if (sig != 14 || looks >= 5)
        _exit(2);
    alarm(60);
}
static void watch(void)
{
    static const int sigs[] = { 4, 5, 6, 8, 10, 11, 12, 14 };
    static char room[65536] __attribute__((aligned(16)));
    struct altstack st = { room, sizeof(room), 0 };     /* also works when the stack itself is the problem */
    struct sigact a = { trouble, 0, 0x41 };     /* SA_SIGINFO | SA_ONSTACK */
    sigaltstack(&st, NULL);
    for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++)
        sigaction(sigs[i], &a, NULL);
}
/* also on the bottom line of the screen */
static void show(const char *s)
{
    size_t z = 0;
    if (s[3] >= '1' && s[3] <= '9')
        step = s[3] - '0';
    alarm(step < 9 ? 60 : 0);
    say(s);
    IOConnectCallStructMethod(conn, 6, s, strlen(s) + 1, NULL, &z);
}
#define SHOW(...) do { char b_[60]; snprintf(b_, sizeof(b_), __VA_ARGS__); show(b_); } while (0)

static void counters(void)
{
    uint32_t c[8] = {0};
    size_t n = sizeof(c);
    int kr = IOConnectCallStructMethod(conn, 41, NULL, 0, c, &n);
    SAY("counters kr=%x jobs=%u failed=%u err=%x raw=%x gp=%u pp=%u fault=%x init=%x",
        kr, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
}

static void *gl;
#define F(ret, name, ...) static ret (*name)(__VA_ARGS__)
F(const char *, glGetString, GLenum); F(GLenum, glGetError, void); F(void, glFinish, void);
F(void, glGenFramebuffers, GLsizei, GLuint *); F(void, glBindFramebuffer, GLenum, GLuint);
F(void, glGenRenderbuffers, GLsizei, GLuint *); F(void, glBindRenderbuffer, GLenum, GLuint);
F(void, glRenderbufferStorage, GLenum, GLenum, GLsizei, GLsizei);
F(void, glFramebufferRenderbuffer, GLenum, GLenum, GLenum, GLuint); F(GLenum, glCheckFramebufferStatus, GLenum);
F(void, glViewport, GLint, GLint, GLsizei, GLsizei); F(void, glEnable, GLenum); F(void, glDisable, GLenum);
F(void, glClear, GLbitfield); F(GLuint, glCreateShader, GLenum); F(void, glCompileShader, GLuint);
F(void, glShaderSource, GLuint, GLsizei, const char **, const GLint *);
F(void, glGetShaderiv, GLuint, GLenum, GLint *); F(void, glGetProgramiv, GLuint, GLenum, GLint *);
F(GLuint, glCreateProgram, void); F(void, glAttachShader, GLuint, GLuint);
F(void, glBindAttribLocation, GLuint, GLuint, const char *); F(void, glLinkProgram, GLuint);
F(void, glUseProgram, GLuint); F(GLint, glGetUniformLocation, GLuint, const char *);
F(void, glUniformMatrix4fv, GLint, GLsizei, uint8_t, const float *); F(void, glUniform4fv, GLint, GLsizei, const float *);
F(void, glEnableVertexAttribArray, GLuint);
F(void, glVertexAttribPointer, GLuint, GLint, GLenum, uint8_t, GLsizei, const void *);
F(void, glDrawArrays, GLenum, GLint, GLsizei); F(void, glGenTextures, GLsizei, GLuint *);
F(void, glBindTexture, GLenum, GLuint); F(void, glTexParameteri, GLenum, GLenum, GLint);
F(void, glTexImage2D, GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
F(void, glReadPixels, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
F(void, glBlendFunc, GLenum, GLenum);
static void (*glClearColor)(float, float, float, float);

static int load_gl(void)
{
    static const struct { const char *n; void *p; } t[] = {
#define E(n) { #n, &n }
        E(glGetString), E(glGetError), E(glFinish), E(glGenFramebuffers), E(glBindFramebuffer), E(glGenRenderbuffers),
        E(glBindRenderbuffer), E(glRenderbufferStorage), E(glFramebufferRenderbuffer), E(glCheckFramebufferStatus),
        E(glViewport), E(glEnable), E(glDisable), E(glClear), E(glCreateShader), E(glCompileShader), E(glShaderSource),
        E(glGetShaderiv), E(glGetProgramiv), E(glCreateProgram), E(glAttachShader), E(glBindAttribLocation),
        E(glLinkProgram), E(glUseProgram), E(glGetUniformLocation), E(glUniformMatrix4fv), E(glUniform4fv),
        E(glEnableVertexAttribArray), E(glVertexAttribPointer), E(glDrawArrays), E(glGenTextures), E(glBindTexture),
        E(glTexParameteri), E(glTexImage2D), E(glReadPixels), E(glBlendFunc), E(glClearColor),
    };
    for (unsigned i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        void *f = dlsym(gl, t[i].n);
        if (!f) {
            SAY("missing %s", t[i].n);
            return -1;
        }
        memcpy(t[i].p, &f, sizeof(f));
    }
    return 0;
}

static uint32_t *px;                    /* RGBA bytes, bottom row first */
static uint32_t at(int x, int y) { return px[y * W + x]; }
static int near(uint32_t a, uint32_t b)
{
    for (int s = 0; s < 32; s += 8) {
        int d = (int)(a >> s & 255) - (int)(b >> s & 255);
        if (d > 4 || d < -4)
            return 0;
    }
    return 1;
}
static int bad;
static void check(const char *what, int x, int y, uint32_t want)
{
    uint32_t got = at(x, y);
    int ok = near(got, want);
    bad += !ok;
    SAY("%s %s at %d,%d: got %08x want %08x", ok ? "ok " : "BAD", what, x, y, got, want);
}
static void grab(void)
{
    memset(px, 0x5a, W * H * 4);
    glReadPixels(0, 0, W, H, 0x1908, 0x1401, px);
}

static float sine(float x)
{
    const float pi = 3.14159265f;
    while (x > pi) x -= 2 * pi;
    while (x < -pi) x += 2 * pi;
    float s = x * x;
    return x * (1 - s * (0.16666667f - s * (0.00833333f - s * (0.00019841f - s * 0.0000027557f))));
}
/* turn about y, then x, then look at it from 4 away */
static void matrix(float *m, float a, float b)
{
    float cy = sine(a + 1.5707963f), sy = sine(a), cx = sine(b + 1.5707963f), sx = sine(b);
    float r[3][3] = { { cy, 0, sy }, { sx * sy, cx, -sx * cy }, { -cx * sy, sx, cx * cy } };
    const float n = 2, f = 8, k = 2.0f;
    for (int c = 0; c < 3; c++) {
        m[c * 4] = k * r[0][c];
        m[c * 4 + 1] = k * r[1][c];
        m[c * 4 + 2] = -(f + n) / (f - n) * r[2][c];
        m[c * 4 + 3] = -r[2][c];
    }
    m[12] = m[13] = 0;
    m[14] = -(f + n) / (f - n) * -4 - 2 * f * n / (f - n);
    m[15] = 4;
}

static GLuint shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    GLint ok = 0;
    SAY("shader object %u", s);
    glShaderSource(s, 1, &src, NULL);
    say("compile");
    glCompileShader(s);
    glGetShaderiv(s, 0x8b81, &ok);
    SAY("shader %x compiled=%d", type, ok);
    return s;
}

static float quad(float z, float *v)
{
    static const float p[6][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,-1}, {1,1}, {-1,1} };
    for (int i = 0; i < 6; i++, v += 5) {
        v[0] = p[i][0]; v[1] = p[i][1]; v[2] = z;
        v[3] = p[i][0] / 2 + 0.5f; v[4] = p[i][1] / 2 + 0.5f;
    }
    return z;
}

static int run(void)
{
    static const float unit[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }, white[4] = { 1, 1, 1, 1 };
    static const float half_red[4] = { 1, 0, 0, 0.5f }, green[4] = { 0, 1, 0, 1 };
    static float q1[30], q2[30], cube[6 * 30];
    void *ob = dlopen("/usr/lib/libobjc.A.dylib", 2);
    void *(*cls)(const char *), *(*sel)(const char *), *(*msg)(void *, void *, ...), *ctx;
    GLuint fb[2], rb[4], tex, vs, fs, pr;
    GLint um, uc, ok = 0;
    uint64_t t0, t1;
    uint32_t n;
    uintptr_t mem = 0;
    size_t msz = 0;
    uint64_t info[4] = {0};
    uint32_t cnt = 4;

    int kr = IOConnectCallScalarMethod(conn, 0, NULL, 0, info, &cnt);
    SAY("info kr=%x id=%x pp=%u pa=%x size=%x", kr, (unsigned)info[0], (unsigned)info[1], (unsigned)info[2], (unsigned)info[3]);
    say("map memory");
    kr = IOConnectMapMemory(conn, 0, mach_task_self_, &mem, &msz, 1);
    SAY("map kr=%x at %x size=%x", kr, (unsigned)mem, (unsigned)msz);
    if (kr || msz < 0x1000000)
        return 10;
    for (n = 0; n < msz / 4; n += 1024)
        ((volatile uint32_t *)mem)[n] = n ^ 0x5aa5a55a;
    for (n = 0, cnt = 0; n < msz / 4; n += 1024)
        cnt += ((volatile uint32_t *)mem)[n] != (n ^ 0x5aa5a55a);
    SAY("memory check: %u wrong", cnt);
    if (cnt)
        return 11;

    SHOW("GL 1 load OpenGLES");
    gl = dlopen("/System/Library/Frameworks/OpenGLES.framework/OpenGLES", 2);
    if (!gl || !ob) {
        SAY("dlopen: %s", dlerror());
        return 12;
    }
    /* Loaded here first only to have the reason in the log if iOS refuses the file. */
    if (!dlopen("/System/Library/Extensions/Mali400GLDriverEX.bundle/Mali400GLDriverEX", 2)) {
        SAY("bundle: %s", dlerror());
        return 13;
    }
    if (load_gl())
        return 14;
    cls = dlsym(ob, "objc_getClass"); sel = dlsym(ob, "sel_registerName"); msg = dlsym(ob, "objc_msgSend");
    SHOW("GL 2 context");
    ctx = msg(msg(cls("EAGLContext"), sel("alloc")), sel("initWithAPI:"), 2);
    SAY("context %s", ctx ? "created" : "FAILED");
    if (!ctx)
        return 15;
    msg(cls("EAGLContext"), sel("setCurrentContext:"), ctx);
    SAY("renderer: %s", glGetString(0x1f01));
    SAY("version: %s", glGetString(0x1f02));

    SHOW("GL 3 clear");
    glGenFramebuffers(2, fb);
    glGenRenderbuffers(4, rb);
    for (n = 0; n < 2; n++) {           /* 0: the small picture, 1: a full screen for the speed test */
        GLsizei w = n ? 720 : W, h = n ? 1280 : H;
        glBindFramebuffer(0x8d40, fb[n]);
        glBindRenderbuffer(0x8d41, rb[2 * n]);
        glRenderbufferStorage(0x8d41, 0x8058, w, h);
        glFramebufferRenderbuffer(0x8d40, 0x8ce0, 0x8d41, rb[2 * n]);
        glBindRenderbuffer(0x8d41, rb[2 * n + 1]);
        glRenderbufferStorage(0x8d41, 0x81a5, w, h);
        glFramebufferRenderbuffer(0x8d40, 0x8d00, 0x8d41, rb[2 * n + 1]);
        SAY("framebuffer %u status %x", n, glCheckFramebufferStatus(0x8d40));
    }
    glBindFramebuffer(0x8d40, fb[0]);
    glViewport(0, 0, W, H);
    glClearColor(0.2f, 0.4f, 0.6f, 1);
    glClear(0x4100);
    grab();
    check("clear", 5, 5, 0xff996633);
    check("clear", W - 5, H - 5, 0xff996633);
    counters();
    if (bad)
        return 16;

    SHOW("GL 4 shaders");
    vs = shader(0x8b31, "attribute vec3 p; attribute vec2 t; uniform mat4 m; varying vec2 v;"
                        "void main() { v = t; gl_Position = m * vec4(p, 1.0); }");
    fs = shader(0x8b30, "precision mediump float; uniform sampler2D s; uniform vec4 c; varying vec2 v;"
                        "void main() { gl_FragColor = texture2D(s, v) * c; }");
    say("link");
    pr = glCreateProgram();
    glAttachShader(pr, vs); glAttachShader(pr, fs);
    glBindAttribLocation(pr, 0, "p"); glBindAttribLocation(pr, 1, "t");
    glLinkProgram(pr);
    glGetProgramiv(pr, 0x8b82, &ok);
    SAY("program linked=%d", ok);
    if (!ok)
        return 17;
    glUseProgram(pr);
    um = glGetUniformLocation(pr, "m"); uc = glGetUniformLocation(pr, "c");

    SHOW("GL 5 texture");
    uint32_t *tx = malloc(64 * 64 * 4);
    for (int y = 0; y < 64; y++)        /* four colours: red, green / blue, white, with a dark edge */
        for (int x = 0; x < 64; x++)
            tx[y * 64 + x] = x < 2 || y < 2 || x > 61 || y > 61 ? 0xff202020 :
                             y < 32 ? (x < 32 ? 0xff2020e0 : 0xff20c020) : (x < 32 ? 0xffe04020 : 0xffe0e0e0);
    glGenTextures(1, &tex);
    glBindTexture(0x0de1, tex);
    glTexParameteri(0x0de1, 0x2801, 0x2601); glTexParameteri(0x0de1, 0x2800, 0x2601);
    glTexParameteri(0x0de1, 0x2802, 0x812f); glTexParameteri(0x0de1, 0x2803, 0x812f);
    glTexImage2D(0x0de1, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, tx);
    quad(0, q1);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, 0x1406, 0, 20, q1);
    glVertexAttribPointer(1, 2, 0x1406, 0, 20, q1 + 3);
    glUniformMatrix4fv(um, 1, 0, unit);
    glUniform4fv(uc, 1, white);
    glDrawArrays(4, 0, 6);
    grab();
    check("texture red", W / 4, H / 4, 0xff2020e0);
    check("texture green", 3 * W / 4, H / 4, 0xff20c020);
    check("texture blue", W / 4, 3 * H / 4, 0xffe04020);
    check("texture white", 3 * W / 4, 3 * H / 4, 0xffe0e0e0);

    SHOW("GL 6 blending");
    glEnable(0x0be2);
    glBlendFunc(0x0302, 0x0303);
    glUniform4fv(uc, 1, half_red);      /* half see-through red over the picture above */
    glDrawArrays(4, 0, 6);
    glDisable(0x0be2);
    grab();
    check("blend on red", W / 4, H / 4, 0xc01010e0);
    check("blend on green", 3 * W / 4, H / 4, 0xc0106020);
    check("blend on white", 3 * W / 4, 3 * H / 4, 0xc07070e0);

    SHOW("GL 7 depth");
    quad(-0.5f, q1); quad(0.5f, q2);
    glClear(0x4100);
    glEnable(0x0b71);
    glUniform4fv(uc, 1, white);
    glDrawArrays(4, 0, 6);              /* near */
    glVertexAttribPointer(0, 3, 0x1406, 0, 20, q2);
    glUniform4fv(uc, 1, green);
    glDrawArrays(4, 0, 6);              /* far: must stay hidden */
    grab();
    check("depth", W / 4, H / 4, 0xff2020e0);
    counters();
    SHOW("GL 8 checks: %d wrong", bad);

    /* Speed: a full screen, four see-through layers, like iOS sliding pages. */
    glBindFramebuffer(0x8d40, fb[1]);
    glViewport(0, 0, 720, 1280);
    glDisable(0x0b71);
    glEnable(0x0be2);
    glVertexAttribPointer(0, 3, 0x1406, 0, 20, q1);
    glVertexAttribPointer(1, 2, 0x1406, 0, 20, q1 + 3);
    glUniform4fv(uc, 1, half_red);
    t0 = mach_absolute_time();
    for (n = 0; n < 60; n++) {
        glClear(0x4100);
        for (int l = 0; l < 4; l++)
            glDrawArrays(4, 0, 6);
        glFinish();
    }
    t1 = mach_absolute_time() - t0;
    {   /* what the time goes to: layers, blending, height of the drawn area; pixel time is in 1/32768 s */
        static const struct { int layers, blend, w, h; } c[] = {
            { 0, 0, 720, 1280 }, { 1, 0, 720, 1280 }, { 1, 1, 720, 1280 }, { 4, 1, 360, 640 }, { 4, 0, 720, 1280 } };
        for (unsigned k = 0; k < sizeof(c) / sizeof(c[0]); k++) {
            uint32_t a[8] = {0}, b[8] = {0};
            size_t z = sizeof(a);
            uint64_t s;
            (c[k].blend ? glEnable : glDisable)(0x0be2);
            glViewport(0, 0, c[k].w, c[k].h);
            IOConnectCallStructMethod(conn, 41, NULL, 0, a, &z);
            s = mach_absolute_time();
            for (n = 0; n < 10; n++) {
                glClear(0x4100);
                for (int l = 0; l < c[k].layers; l++)
                    glDrawArrays(4, 0, 6);
                glFinish();
            }
            s = mach_absolute_time() - s;
            z = sizeof(b);
            IOConnectCallStructMethod(conn, 41, NULL, 0, b, &z);
            SAY("speed %d layers blend %d %dx%d: 10 frames %u ms, gp %u pp %u", c[k].layers, c[k].blend, c[k].w, c[k].h,
                (unsigned)(s * 1000 / 32768), b[4] - a[4], b[5] - a[5]);
        }
        glEnable(0x0be2);
        glViewport(0, 0, 720, 1280);
    }
    SAY("full screen, 4 layers: 60 frames in %u ms", (unsigned)(t1 * 1000 / 32768));
    SHOW("GL 9 full screen %u ms/frame", (unsigned)(t1 * 1000 / 32768 / 60));
    counters();
    usleep(3000000);

    /* A cube, for the eye. */
    glBindFramebuffer(0x8d40, fb[0]);
    glViewport(0, 0, W, H);
    glDisable(0x0be2);
    glEnable(0x0b71);
    for (int f = 0; f < 6; f++) {
        float *v = cube + 30 * f, t[30];
        quad(1, t);
        for (int i = 0; i < 6; i++) {
            float a = t[5 * i], b = t[5 * i + 1], s = f & 1 ? -1 : 1;
            v[5 * i + f / 2] = s;
            v[5 * i + (f / 2 + 1) % 3] = a;
            v[5 * i + (f / 2 + 2) % 3] = b;
            v[5 * i + 3] = t[5 * i + 3]; v[5 * i + 4] = t[5 * i + 4];
        }
    }
    glVertexAttribPointer(0, 3, 0x1406, 0, 20, cube);
    glVertexAttribPointer(1, 2, 0x1406, 0, 20, cube + 3);
    glUniform4fv(uc, 1, white);
    glClearColor(0.1f, 0.1f, 0.2f, 1);
    t0 = mach_absolute_time();
    for (n = 0; SECONDS(mach_absolute_time() - t0) < 120; n++) {
        float m[16], a = (float)(mach_absolute_time() - t0) / 32768.0f;
        uint32_t *out = (uint32_t *)mem;
        uint64_t in[3] = { info[2], W, H };
        uint32_t z = 0;
        matrix(m, a, a * 0.6f);
        glUniformMatrix4fv(um, 1, 0, m);
        glClear(0x4100);
        glDrawArrays(4, 0, 36);
        grab();
        for (int y = 0; y < H; y++)     /* the screen wants BGRA and the top row first */
            for (int x = 0; x < W; x++) {
                uint32_t c = px[(H - 1 - y) * W + x];
                out[y * W + x] = (c & 0xff00ff00) | (c & 255) << 16 | (c >> 16 & 255);
            }
        kr = IOConnectCallScalarMethod(conn, 40, in, 3, NULL, &z);
        if (!n) {
            SAY("cube: show kr=%x middle %08x", kr, at(W / 2, H / 2));
            SHOW("GL OK=%d wrong. Cube for 2 minutes", bad);
        }
    }
    SAY("cube: %u frames in 120 s, GL error %x", n, glGetError());
    counters();
    return bad ? 18 : 0;
}

int main(void)
{
    uint32_t svc = 0, z = 0;
    uint64_t in[3] = {0};
    int i, kr = -1;
    logfd = open("/var/mobile/Library/Logs/J3GL.log", 0x0601, 0644);
    say("j3gltest: waiting for the graphics chip");
    for (i = 0; i < 600 && !svc; i++) {
        svc = IOServiceGetMatchingService(kIOMasterPortDefault, IOServiceMatching("SGXDriver543"));
        if (!svc)
            usleep(2000000);
    }
    if (svc)
        kr = IOServiceOpen(svc, mach_task_self_, 0, &conn);
    SAY("service=%x after %d looks, open kr=%x", svc, i, kr);
    if (kr)
        return 1;
    px = malloc(W * H * 4);
    watch();
    kr = run();
    alarm(0);
    SAY("result %d, wrong %d", kr, bad);
    if (kr) {
        counters();
        SHOW("GL stopped: %d, wrong %d", kr, bad);
        usleep(30000000);
    }
    IOConnectCallScalarMethod(conn, 40, in, 3, NULL, &z);
    say("end");
    return 0;
}
