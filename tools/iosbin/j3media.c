/* /usr/lib/libj3media.dylib (Run 232), loaded by mediaserverd: why it ends, and where it waits.  After a crash it ends quietly:
 * in Run 77 iOS's handling of this service's crash stopped the phone.  Its sandbox allows no files
 * of its own, so everything goes to the error output, which j3mediad.c sends to /var/mobile/Library/Logs/j3media.log; iOS's messages go there too. */
extern long write(int, const void *, unsigned long);
extern int usleep(unsigned);
extern void *dlsym(void *, const char *);
extern unsigned mach_task_self_;

static int (*p_sigaction)(int, const void *, void *), (*p_atexit)(void (*)(void));
static void (*p_end)(int);
static int (*p_read)(unsigned, unsigned, unsigned, unsigned, unsigned *), (*p_threads)(unsigned, unsigned **, unsigned *);
static int (*p_state)(unsigned, int, unsigned *, unsigned *), (*p_stop)(unsigned), (*p_go)(unsigned), (*p_port)(unsigned, unsigned);
static int (*p_free)(unsigned, unsigned, unsigned);
static unsigned (*p_self)(void), (*p_images)(void), (*p_head)(unsigned);
static const char *(*p_image)(unsigned);

/* a line is written in one piece: several threads write */
struct line { unsigned n; char s[600]; };
static void add(struct line *l, const char *s) { while (*s && l->n < sizeof(l->s) - 1) l->s[l->n++] = *s++; }
static void hex(struct line *l, unsigned v)
{
    int k;
    if (l->n + 10 > sizeof(l->s)) return;
    l->s[l->n++] = ' ';
    for (k = 28; k >= 0; k -= 4) l->s[l->n++] = "0123456789abcdef"[v >> k & 15];
}
static void end(struct line *l) { l->s[l->n++] = '\n'; (void)write(2, l->s, l->n); }

static void walk(struct line *l, unsigned fp)
{
    unsigned n;
    for (n = 0; n < 40 && fp && !(fp & 3); n++) {
        unsigned rec[2], got = 0;
        if (p_read(mach_task_self_, fp, 8, (unsigned)(unsigned long)rec, &got) || got != 8)
            break;
        hex(l, rec[1]);
        if (rec[0] <= fp)
            break;
        fp = rec[0];
    }
}
static int has(const char *s, const char *w)
{
    for (; *s; s++) {
        unsigned i = 0;
        while (w[i] && s[i] == w[i]) i++;
        if (!w[i]) return 1;
    }
    return 0;
}
static void images(void)                /* the program itself and the plug-ins; everything else is in the shared cache */
{
    static unsigned known;
    unsigned i, n = p_images();
    for (i = known; i < n; i++) {
        const char *s = p_image(i);
        if (s && (!i || has(s, "/Audio/") || has(s, "libSystem.B"))) {
            struct line l = { 0, { 0 } };
            add(&l, "J3 image"); hex(&l, p_head(i)); add(&l, " "); add(&l, s); end(&l);
        }
    }
    known = n;
}
static void on_signal(int sig, void *info, void *uc)
{
    const unsigned *m = *(const unsigned *const *)((const char *)uc + 28), *r = m + 3;   /* fault status, address; r0-r15 */
    struct line l = { 0, { 0 } };
    (void)info;
    add(&l, "J3 signal"); hex(&l, (unsigned)sig); add(&l, " address"); hex(&l, m[2]); add(&l, " pc"); hex(&l, r[15]); hex(&l, r[14]);
    add(&l, " from"); walk(&l, r[7]); end(&l);
    images();
    p_end(128 + sig);
}
static void on_exit(void)
{
    struct line l = { 0, { 0 } };
    add(&l, "J3 exit from"); walk(&l, (unsigned)(unsigned long)__builtin_frame_address(0)); end(&l);
}
static void *watch(void *arg)
{
    unsigned t, i, self = p_self();
    (void)arg;
    for (t = 0; t < 180; t++) {
        unsigned *list = 0, count = 0;
        usleep(t < 10 ? 1000000 : 5000000);
        images();
        if (p_threads(mach_task_self_, &list, &count))
            continue;
        for (i = 0; i < count; i++) {
            if (list[i] != self && (t == 2 || t == 9 || t == 25 || (!i && t % 12 == 0)) && !p_stop(list[i])) {
                unsigned st[17], n = 17;
                struct line l = { 0, { 0 } };
                int kr = p_state(list[i], 1, st, &n);
                add(&l, "J3 time"); hex(&l, t); add(&l, " thread"); hex(&l, i); hex(&l, count);
                if (!kr) { add(&l, " pc"); hex(&l, st[15]); hex(&l, st[14]); add(&l, " from"); walk(&l, st[7]); }
                p_go(list[i]);          /* write only when it runs again */
                end(&l);
            }
            p_port(mach_task_self_, list[i]);
        }
        p_free(mach_task_self_, (unsigned)(unsigned long)list, count * 4);
    }
    return 0;
}

__attribute__((constructor)) static void start(void)
{
    static const int sigs[] = { 4, 5, 6, 8, 10, 11, 12 };
    static const struct { void (*f)(int, void *, void *); unsigned mask; int flags; } mine = { on_signal, 0, 0x41 };    /* SA_SIGINFO | SA_ONSTACK */
    void *d = (void *)-2, *th;
    int (*make)(void **, const void *, void *(*)(void *), void *);
    unsigned i;
    struct line l = { 0, { 0 } };
    const struct { void *to; const char *name; } g[] = {
        { &p_sigaction, "sigaction" }, { &p_atexit, "atexit" }, { &p_end, "_exit" }, { &p_read, "vm_read_overwrite" }, { &p_threads, "task_threads" },
        { &p_state, "thread_get_state" }, { &p_stop, "thread_suspend" }, { &p_go, "thread_resume" }, { &p_port, "mach_port_deallocate" },
        { &p_free, "vm_deallocate" }, { &p_self, "mach_thread_self" }, { &p_images, "_dyld_image_count" },
        { &p_head, "_dyld_get_image_header" }, { &p_image, "_dyld_get_image_name" }, { &make, "pthread_create" } };
    for (i = 0; i < sizeof(g) / sizeof(g[0]); i++)
        if (!(*(void **)g[i].to = dlsym(d, g[i].name))) {
            add(&l, "J3 missing "); add(&l, g[i].name); end(&l);
            return;                     /* everything stays as Apple made it */
        }
    add(&l, "J3 sound service starts"); hex(&l, (unsigned)(unsigned long)p_threads); end(&l);
    for (i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++)
        p_sigaction(sigs[i], &mine, 0);
    p_atexit(on_exit);
    images();
    (void)make(&th, 0, watch, 0);
}
