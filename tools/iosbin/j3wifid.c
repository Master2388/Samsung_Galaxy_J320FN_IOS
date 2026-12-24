/* /usr/lib/libj3wifid.dylib, loaded by wifid and, since Run 197, by Settings (tools/iosbin/patch_sb_probe.py adds the load command).
 * identityservicesd and profiled are switched off on this port.  IDSDaemonController and MCProfileConnection then connect
 * again and again without a pause: in Run 194 wifid used most of a core for that, was ended after about a minute, and never
 * asked our driver anything.  Same cure as for SpringBoard since Run 138 (j3probe.c): do not connect.
 * Settings did the same from its Wi-Fi page on in Run 196: one core busy until the phone was switched off.
 * Also writes where the threads are to /var/log/j3wifid.log (Settings: /var/mobile/Library/Logs/j3settings.log), every 10 s for five minutes: addresses only, no names. */
typedef signed char BOOL;
typedef void *id, *SEL, *Class, *Method;
typedef void (*IMP)(void);
extern Class objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Method class_getInstanceMethod(Class, SEL);
extern IMP method_setImplementation(Method, IMP);
extern int open(const char *, int, ...);
extern long write(int, const void *, unsigned long);
extern int usleep(unsigned);
extern void *dlsym(void *, const char *);
extern unsigned mach_task_self_;

static int out = -1;
static void put(const char *s)
{
    unsigned long n = 0;
    while (s[n])
        n++;
    if (out >= 0)
        (void)write(out, s, n);
}
static void hex(unsigned v)
{
    char b[12] = " 0x";
    int i;
    for (i = 0; i < 8; i++)
        b[3 + i] = "0123456789abcdef"[v >> (28 - 4 * i) & 15];
    b[11] = 0;
    put(b);
}

static unsigned skipped[4];
static void no_mc(id self, SEL cmd) { (void)self; (void)cmd; skipped[0]++; }
static void no_mc_pub(id self, SEL cmd) { (void)self; (void)cmd; skipped[1]++; }
static void no_ids(id self, SEL cmd, BOOL launch, id services, id commands, unsigned caps)
{
    (void)self; (void)cmd; (void)launch; (void)services; (void)commands; (void)caps;
    skipped[2]++;
}
static void no_ids_wait(id self, SEL cmd) { (void)self; (void)cmd; skipped[3]++; }

static void hooks(void)
{
    static const struct { const char *cls, *sel; IMP imp; } h[4] = {
        { "MCProfileConnection", "_createAndResumeXPCConnection", (IMP)no_mc },
        { "MCProfileConnection", "_createAndResumePublicXPCConnection", (IMP)no_mc_pub },
        { "IDSDaemonController", "_connectToDaemonWithLaunch:services:commands:capabilities:", (IMP)no_ids },
        { "IDSDaemonController", "blockUntilConnected", (IMP)no_ids_wait },
    };
    static unsigned done;
    unsigned i;
    for (i = 0; i < 4; i++) {
        Class c = done >> i & 1 ? 0 : objc_getClass(h[i].cls);
        Method m = c ? class_getInstanceMethod(c, sel_registerName(h[i].sel)) : 0;
        if (m) {
            method_setImplementation(m, h[i].imp);
            done |= 1u << i;
            put("hook"); hex(i); put("\n");
        }
    }
}

static int (*p_threads)(unsigned, unsigned **, unsigned *), (*p_info)(unsigned, int, int *, unsigned *),
    (*p_state)(unsigned, int, unsigned *, unsigned *), (*p_stop)(unsigned), (*p_go)(unsigned),
    (*p_read)(unsigned, unsigned, unsigned, unsigned, unsigned *), (*p_free)(unsigned, unsigned, unsigned), (*p_port)(unsigned, unsigned);
static unsigned (*p_self)(void);

static void look(unsigned th, unsigned idx, unsigned use)
{
    unsigned st[17], fr[24], cnt = 17, n = 0, fp, i;
    int kr;
    if (p_stop(th))
        return;
    kr = p_state(th, 1, st, &cnt);
    for (fp = kr ? 0 : st[7]; n < 24 && fp && !(fp & 3); ) {
        unsigned rec[2], got = 0;
        if (p_read(mach_task_self_, fp, 8, (unsigned)rec, &got) || got != 8)
            break;
        fr[n++] = rec[1];
        if (rec[0] <= fp)
            break;
        fp = rec[0];
    }
    p_go(th);                           /* write only when it runs again */
    if (kr)
        return;
    put("thread"); hex(idx); put(" use"); hex(use); put(" pc"); hex(st[15]); hex(st[14]); put(" from");
    for (i = 0; i < n; i++)
        hex(fr[i]);
    put("\n");
}

static void *watch(void *arg)
{
    unsigned t, i, self = p_self();
    (void)arg;
    for (t = 0; t < 30; t++) {
        unsigned *list = 0, count = 0;
        usleep(t ? 10000000 : 3000000);
        hooks();
        put("time"); hex(t); put(" threads");
        if (p_threads(mach_task_self_, &list, &count))
            count = 0;
        hex(count); put(" skipped");
        for (i = 0; i < 4; i++)
            hex(skipped[i]);
        put("\n");
        for (i = 0; i < count; i++) {
            int info[10];
            unsigned ic = 10;
            if (list[i] != self && !p_info(list[i], 3, info, &ic) && (!i || info[6] == 1 || info[4] > 10))
                look(list[i], i, (unsigned)info[4]);
            p_port(mach_task_self_, list[i]);
        }
        if (count)
            p_free(mach_task_self_, (unsigned)list, count * 4);
    }
    return 0;
}

__attribute__((constructor)) static void start(void)
{
    void *d = (void *)-2, *t;           /* RTLD_DEFAULT */
    int (*make)(void **, const void *, void *(*)(void *), void *);
    out = open("/var/log/j3wifid.log", 0x0209, 0644);                   /* write, append, create */
    if (out < 0)                        /* Settings is not root */
        out = open("/var/mobile/Library/Logs/j3settings.log", 0x0209, 0644);
    put("program starts\n");
    hooks();
    *(void **)&p_threads = dlsym(d, "task_threads");
    *(void **)&p_info = dlsym(d, "thread_info");
    *(void **)&p_state = dlsym(d, "thread_get_state");
    *(void **)&p_stop = dlsym(d, "thread_suspend");
    *(void **)&p_go = dlsym(d, "thread_resume");
    *(void **)&p_read = dlsym(d, "vm_read_overwrite");
    *(void **)&p_free = dlsym(d, "vm_deallocate");
    *(void **)&p_port = dlsym(d, "mach_port_deallocate");
    *(void **)&p_self = dlsym(d, "mach_thread_self");
    *(void **)&make = dlsym(d, "pthread_create");
    if (!p_threads || !p_info || !p_state || !p_stop || !p_go || !p_read || !p_free || !p_port || !p_self || !make)
        return;
    { unsigned (*slide)(unsigned); *(void **)&slide = dlsym(d, "_dyld_get_image_vmaddr_slide");
      put("slide"); hex(slide ? slide(0) : 0); put(" task_threads"); hex((unsigned)(unsigned long)p_threads); put("\n"); }
    (void)make(&t, 0, watch, 0);
}
