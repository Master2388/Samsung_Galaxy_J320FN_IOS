/*
 * A turning cube, drawn with OpenGL ES in an ordinary app window (CAEAGLLayer), with the pictures per second below it.
 * Tests what a 3D app needs from our graphics driver.  Written in C against the Objective-C runtime: no iOS SDK needed.
 * It is installed in place of Tips.app's program, because iOS already lists that app and it does nothing without a network.
 */
#include <stdint.h>
#include <stddef.h>
typedef void *id, *SEL, *Class;
typedef struct { float x, y, w, h; } Rect;
extern id objc_getClass(const char *), object_getClass(id), objc_allocateClassPair(id, const char *, size_t);
extern void objc_registerClassPair(id), objc_msgSend(void), objc_msgSend_stret(void);
extern SEL sel_registerName(const char *);
extern signed char class_addMethod(id, SEL, void *, const char *);
extern int UIApplicationMain(int, char **, id, id);
extern int snprintf(char *, size_t, const char *, ...), open(const char *, int, ...), mkdir(const char *, uint32_t);
extern long write(int, const void *, size_t);
extern char *getenv(const char *);
extern float sinf(float), cosf(float);
extern double CACurrentMediaTime(void);
extern id const kCFRunLoopCommonModes;      /* iOS compares its address, not its text: an own copy never runs */
extern uint32_t glCreateShader(uint32_t), glCreateProgram(void), glGetError(void), glCheckFramebufferStatus(uint32_t);
extern int glGetUniformLocation(uint32_t, const char *);
extern void glShaderSource(uint32_t, int, const char **, const int *), glCompileShader(uint32_t), glAttachShader(uint32_t, uint32_t),
    glGetShaderiv(uint32_t, uint32_t, int *), glGetProgramiv(uint32_t, uint32_t, int *),
    glBindAttribLocation(uint32_t, uint32_t, const char *), glLinkProgram(uint32_t), glUseProgram(uint32_t),
    glGenRenderbuffers(int, uint32_t *), glBindRenderbuffer(uint32_t, uint32_t), glGenFramebuffers(int, uint32_t *),
    glBindFramebuffer(uint32_t, uint32_t), glFramebufferRenderbuffer(uint32_t, uint32_t, uint32_t, uint32_t),
    glGetRenderbufferParameteriv(uint32_t, uint32_t, int *), glViewport(int, int, int, int),
    glVertexAttribPointer(uint32_t, int, uint32_t, uint8_t, int, const void *), glEnableVertexAttribArray(uint32_t),
    glUniformMatrix4fv(int, int, uint8_t, const float *), glEnable(uint32_t), glClearColor(float, float, float, float),
    glClear(uint32_t), glDrawArrays(uint32_t, int, int),
    glRenderbufferStorage(uint32_t, uint32_t, int, int), glReadPixels(int, int, int, int, uint32_t, uint32_t, void *);
#define RB 0x8d41u
#define FB 0x8d40u
#define S(n) sel_registerName(n)
/* M(result, argument types...)(object, S("selector"), arguments...) */
#define M(r, ...) ((r (*)(id, SEL, ##__VA_ARGS__))objc_msgSend)
static id str(const char *s) { return M(id, const char *)(objc_getClass("NSString"), S("stringWithUTF8String:"), s); }
static id make(const char *cls) { return M(id)(M(id)(objc_getClass(cls), S("alloc")), S("init")); }

static int fd = -1;
#define SAY(...) do { char b_[200]; int n_ = snprintf(b_, sizeof(b_), __VA_ARGS__); if (fd >= 0 && n_ > 0) write(fd, b_, (size_t)n_); } while (0)
static id window, view, label, ctx, dlink;
static int w, h, um, ready;
static float cube[36 * 6];

static Class layer_class(id self, SEL s) { (void)self; (void)s; return objc_getClass("CAEAGLLayer"); }

static uint32_t shader(uint32_t kind, const char *src)
{
    uint32_t s = glCreateShader(kind);
    int ok = 0;
    glShaderSource(s, 1, &src, 0);
    glCompileShader(s);
    glGetShaderiv(s, 0x8b81, &ok);
    SAY("shader %x ok=%d\n", kind, ok);
    return s;
}

/* Can a shader read what is already drawn (Maps needs it)?  Red, green and blue are mixed in a way that shows an exchange. */
static int reads;
static void read_check(void)
{
    static const signed char q[12] = { -1,-1, 1,-1, 1,1, -1,-1, 1,1, -1,1 };
    static uint8_t px[32 * 32 * 4];
    float r = .2f, g = .4f, b = .6f, r1;
    uint32_t p = glCreateProgram(), rb, fb;
    int i, k, ok = 0;
    glAttachShader(p, shader(0x8b31, "attribute vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }"));
    glAttachShader(p, shader(0x8b30, "#extension GL_EXT_shader_framebuffer_fetch : require\nprecision mediump float;\n"
        "void main() { vec4 l = gl_LastFragData[0]; gl_FragColor = vec4(l.b, l.r * 0.5, 1.0 - l.g, 1.0); }"));
    glBindAttribLocation(p, 0, "p");
    glLinkProgram(p);
    glGetProgramiv(p, 0x8b82, &ok);
    SAY("read check: program ok=%d\n", ok);
    if (!ok)
        return;
    glUseProgram(p);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(RB, rb);
    glRenderbufferStorage(RB, 0x8058, 32, 32);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(FB, fb);
    glFramebufferRenderbuffer(FB, 0x8ce0, RB, rb);
    glViewport(0, 0, 32, 32);
    glVertexAttribPointer(0, 2, 0x1400, 0, 0, q);
    glEnableVertexAttribArray(0);
    glClearColor(r, g, b, 1.f);
    glClear(0x4000);
    for (i = 0; i < 3; i++) {           /* over a clear; over a picture from memory; twice in one go */
        for (k = 0; k < (i == 2 ? 2 : 1); k++) {
            glDrawArrays(4, 0, 6);
            r1 = r; r = b; b = 1.f - g; g = r1 * .5f;
        }
        glReadPixels(0, 0, 32, 32, 0x1908, 0x1401, px);
        for (k = 0, ok = 1; k < 32 * 32; k++) {
            int d0 = px[4 * k] - (int)(r * 255.f + .5f), d1 = px[4 * k + 1] - (int)(g * 255.f + .5f), d2 = px[4 * k + 2] - (int)(b * 255.f + .5f);
            ok &= d0 < 5 && d0 > -5 && d1 < 5 && d1 > -5 && d2 < 5 && d2 > -5;
        }
        reads += ok;
        SAY("read check %d: ok=%d got %d %d %d want %d %d %d\n", i, ok, px[0], px[1], px[2],
            (int)(r * 255.f + .5f), (int)(g * 255.f + .5f), (int)(b * 255.f + .5f));
    }
    SAY("read check: GL error %x\n", glGetError());
}

static void gl_start(id layer)
{
    uint32_t p, rb, fb;
    int f, i, k, ok = 0;
    float *v = cube;
    ctx = M(id, uint32_t)(M(id)(objc_getClass("EAGLContext"), S("alloc")), S("initWithAPI:"), 2u);
    SAY("context %p\n", ctx);
    if (!ctx || !M(signed char, id)(objc_getClass("EAGLContext"), S("setCurrentContext:"), ctx))
        return;
    read_check();
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(RB, rb);
    i = M(signed char, uint32_t, id)(ctx, S("renderbufferStorage:fromDrawable:"), RB, layer);
    glGetRenderbufferParameteriv(RB, 0x8d42, &w);
    glGetRenderbufferParameteriv(RB, 0x8d43, &h);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(FB, fb);
    glFramebufferRenderbuffer(FB, 0x8ce0, RB, rb);
    SAY("storage %d, %dx%d, framebuffer %x\n", i, w, h, glCheckFramebufferStatus(FB));
    if (w <= 0 || h <= 0)
        return;
    p = glCreateProgram();
    glAttachShader(p, shader(0x8b31, "attribute vec3 p; attribute vec3 c; uniform mat4 m; varying vec3 v;"
                                     "void main() { v = c; gl_Position = m * vec4(p, 1.0); }"));
    glAttachShader(p, shader(0x8b30, "precision mediump float; varying vec3 v; void main() { gl_FragColor = vec4(v, 1.0); }"));
    glBindAttribLocation(p, 0, "p");
    glBindAttribLocation(p, 1, "c");
    glLinkProgram(p);
    glGetProgramiv(p, 0x8b82, &ok);
    glUseProgram(p);
    um = glGetUniformLocation(p, "m");
    for (f = 0; f < 6; f++) {           /* each side: two triangles, its own colour, counter-clockwise from outside */
        static const signed char q[6][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,-1}, {1,1}, {-1,1} };
        static const float col[6][3] = { {1,.25f,.2f}, {1,.6f,.1f}, {.2f,.8f,.3f}, {.95f,.9f,.2f}, {.2f,.45f,1}, {.9f,.9f,.95f} };
        int a = f >> 1, neg = f & 1;
        for (i = 0; i < 6; i++, v += 6) {
            v[a] = neg ? -1.f : 1.f;
            v[(a + 1) % 3] = q[i][neg];
            v[(a + 2) % 3] = q[i][!neg];
            for (k = 0; k < 3; k++)
                v[3 + k] = col[f][k];
        }
    }
    glVertexAttribPointer(0, 3, 0x1406, 0, 24, cube);
    glVertexAttribPointer(1, 3, 0x1406, 0, 24, cube + 3);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnable(0x0b44);                   /* sides that face away are not drawn */
    glViewport(0, 0, w, h);
    glClearColor(.08f, .1f, .16f, 1.f);
    ready = 1;
    SAY("program ok=%d, GL error %x\n", ok, glGetError());
}

static void tick(id self, SEL s, id l)
{
    static double t0, t1;
    static uint32_t n, sec;
    double t = CACurrentMediaTime();
    float a, b, ca, sa, cb, sb, m[16], ax, ay;
    (void)self; (void)s; (void)l;
    if (!ready)
        return;
    if (!t0) {
        t0 = t1 = t;
        SAY("first tick\n");
    }
    a = (float)(t - t0) * 1.1f;
    b = (float)(t - t0) * .7f;
    ca = cosf(a); sa = sinf(a); cb = cosf(b); sb = sinf(b);
    ax = 2.2f; ay = ax * (float)w / (float)h;
    /* turn about y, then x, move back by 6, perspective from 1 to 20; columns */
    m[0] = ax * ca;  m[1] = ay * sa * sb;   m[2] = sa * cb;  m[3] = m[2];
    m[4] = 0;        m[5] = ay * cb;        m[6] = -sb;      m[7] = m[6];
    m[8] = ax * sa;  m[9] = -ay * ca * sb;  m[10] = -ca * cb; m[11] = m[10];
    m[12] = 0;       m[13] = 0;             m[14] = 6.f;     m[15] = 6.f;
    m[2] *= 21.f / 19.f; m[6] *= 21.f / 19.f; m[10] *= 21.f / 19.f; m[14] = 6.f * 21.f / 19.f - 40.f / 19.f;
    glClear(0x4000);
    glUniformMatrix4fv(um, 1, 0, m);
    glDrawArrays(4, 0, 36);
    M(signed char, uint32_t)(ctx, S("presentRenderbuffer:"), RB);
    if (!n++ && !sec)
        SAY("first picture done, GL error %x\n", glGetError());
    if (t - t1 >= 1.) {
        char txt[64];
        uint32_t r = (uint32_t)((double)n * 10. / (t - t1) + .5);
        snprintf(txt, sizeof(txt), "%u.%u pictures a second, read %d of 3", r / 10u, r % 10u, reads);
        M(void, id)(label, S("setText:"), str(txt));
        if (sec++ < 300u)
            SAY("%u s: %s, GL error %x\n", sec, txt, glGetError());
        n = 0;
        t1 = t;
    }
}

static void paused(int p) { if (dlink) M(void, signed char)(dlink, S("setPaused:"), (signed char)p); }
static void active(id self, SEL s, id a) { (void)self; (void)s; (void)a; SAY("active\n"); paused(0); }
static void resign(id self, SEL s, id a) { (void)self; (void)s; (void)a; SAY("resign\n"); paused(1); }

static signed char launched(id self, SEL s, id app, id opt)
{
    id screen = M(id)(objc_getClass("UIScreen"), S("mainScreen")), layer, vc, white = M(id)(objc_getClass("UIColor"), S("whiteColor"));
    Rect r = ((Rect (*)(id, SEL))objc_msgSend_stret)(screen, S("bounds")), lr;
    float scale = M(float)(screen, S("scale"));
    char p[400];
    const char *home = getenv("HOME");
    (void)s; (void)app; (void)opt;
    if (home && snprintf(p, sizeof(p), "%s/Library/Logs", home) < 380) {
        mkdir(p, 0755);
        snprintf(p, sizeof(p), "%s/Library/Logs/j3cube.log", home);
        fd = open(p, 0x601, 0644);
    }
    SAY("screen %dx%d scale %d\n", (int)r.w, (int)r.h, (int)scale);
    window = M(id, Rect)(M(id)(objc_getClass("UIWindow"), S("alloc")), S("initWithFrame:"), r);
    vc = make("UIViewController");
    view = M(id, Rect)(M(id)(objc_getClass("J3CubeView"), S("alloc")), S("initWithFrame:"), r);
    layer = M(id)(view, S("layer"));
    M(void, float)(view, S("setContentScaleFactor:"), scale);
    M(void, signed char)(layer, S("setOpaque:"), 1);
    M(void, id)(vc, S("setView:"), view);
    lr = (Rect){ 0, r.h - 80.f, r.w, 40.f };
    label = M(id, Rect)(M(id)(objc_getClass("UILabel"), S("alloc")), S("initWithFrame:"), lr);
    M(void, id)(label, S("setTextColor:"), white);
    M(void, int)(label, S("setTextAlignment:"), 1);
    M(void, id)(label, S("setText:"), str("Starting"));
    M(void, id)(view, S("addSubview:"), label);
    M(void, id)(window, S("setRootViewController:"), vc);
    M(void)(window, S("makeKeyAndVisible"));
    gl_start(layer);
    if (!ready)
        M(void, id)(label, S("setText:"), str("No graphics chip"));
    dlink = M(id, id, SEL)(objc_getClass("CADisplayLink"), S("displayLinkWithTarget:selector:"), self, S("tick:"));
    M(void, id, id)(dlink, S("addToRunLoop:forMode:"), M(id)(objc_getClass("NSRunLoop"), S("mainRunLoop")), kCFRunLoopCommonModes);
    return 1;
}

int main(int argc, char **argv)
{
    id pool = make("NSAutoreleasePool"), c;
    c = objc_allocateClassPair(objc_getClass("UIView"), "J3CubeView", 0);
    class_addMethod(object_getClass(c), S("layerClass"), (void *)layer_class, "#@:");
    objc_registerClassPair(c);
    c = objc_allocateClassPair(objc_getClass("UIResponder"), "J3CubeDelegate", 0);
    class_addMethod(c, S("application:didFinishLaunchingWithOptions:"), (void *)launched, "c@:@@");
    class_addMethod(c, S("applicationDidBecomeActive:"), (void *)active, "v@:@");
    class_addMethod(c, S("applicationWillResignActive:"), (void *)resign, "v@:@");
    class_addMethod(c, S("tick:"), (void *)tick, "v@:@");
    objc_registerClassPair(c);
    (void)pool;
    return UIApplicationMain(argc, argv, 0, str("J3CubeDelegate"));
}
