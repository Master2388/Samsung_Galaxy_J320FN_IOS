/* /usr/libexec/j3mediad (Run 232): starts iOS's sound service once, two minutes after iOS itself, watches it (Run 232: three minutes,
 * Run 233: 15, since Run 239 without end) and takes it away for good if it ends by itself.  The service and its names are not known to launchd before that, so nothing waits for them during
 * the start, and afterwards everybody gets a quick no again.  The job is Apple's own (com.apple.mediaserverd.plist), without KeepAlive.
 * tools/iosbin/build_media.sh makes media_names.h from that file. */
extern int open(const char *, int, ...);
extern long write(int, const void *, unsigned long);
extern int usleep(unsigned);
extern int unlink(const char *);
extern int close(int);
extern int chmod(const char *, unsigned short);
extern void *dlsym(void *, const char *);
#include "media_names.h"
#define WAIT_S  120
#define WATCH_S 0x7ffffff0              /* looks, not seconds: no end */
#define UP_S    10
#define UP_FILE "/var/log/j3media.up"          /* there while the service runs: j3probe.c lets SpringBoard use it then (Run 238) */
#define LABEL   "com.apple.mediaserverd"

typedef void *LD;
static LD (*l_alloc)(int), (*l_str)(const char *), (*l_bool)(unsigned char), (*l_msg)(LD);
static unsigned char (*l_put)(LD, LD, const char *), (*l_set)(LD, LD, unsigned long);
static int (*l_type)(LD), (*l_errno)(LD), (*p_list)(void *, int), (*p_name)(int, void *, unsigned);
enum { T_DICT = 1, T_ARRAY = 2, T_ERRNO = 9 };

static int out = -1;
static void put(const char *s) { unsigned long n = 0; while (s[n]) n++; if (out >= 0) (void)write(out, s, n); }
static void num(int v)
{
    char b[12];
    int i = 11;
    unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v, q;
    b[i] = 0;
    do {                                /* without a division: there is no library for it */
        unsigned k;
        for (q = 0, k = u; k >= 10; k -= 10) q++;
        b[--i] = (char)('0' + k); u = q;
    } while (u);
    if (v < 0) b[--i] = '-';
    put(" "); put(b + i);
}

static int find(void)                   /* process number of the service, 0 = not there, -1 = cannot look */
{
    static int pid[1024];
    static const char want[] = "mediaserverd";
    int n = p_list(pid, sizeof(pid)), i, k;
    if (n <= 0)
        return -1;
    for (i = 0; i < n && i < 1024; i++) {
        char nm[64] = { 0 };
        if (pid[i] <= 0 || p_name(pid[i], nm, sizeof(nm)) <= 0)
            continue;
        for (k = 0; want[k] && nm[k] == want[k]; k++) { }
        if (!want[k] && !nm[k])
            return pid[i];
    }
    return 0;
}

static LD dict(void) { return l_alloc(T_DICT); }
static int send(LD what, const char *order)
{
    LD m = dict(), r;
    l_put(m, what, order);
    r = l_msg(m);
    if (!r)
        return -1;
    return l_type(r) == T_ERRNO ? l_errno(r) : 1000 + l_type(r);
}
static int submit(void)
{
    LD job = dict(), names = dict(), args = l_alloc(T_ARRAY), one;
    unsigned i;
    for (i = 0; i < sizeof(media_names) / sizeof(media_names[0]); i++) {
        if (media_names[i].reset) {
            one = dict();
            l_put(one, l_bool(1), "ResetAtClose");
        } else
            one = l_bool(1);
        l_put(names, one, media_names[i].name);
    }
    l_set(args, l_str("/usr/sbin/mediaserverd"), 0);
    l_put(job, l_str(LABEL), "Label");
    l_put(job, args, "ProgramArguments");
    l_put(job, names, "MachServices");
    l_put(job, l_str("mobile"), "UserName");
    l_put(job, l_str("Interactive"), "POSIXSpawnType");
    l_put(job, l_str("/var/mobile/Library/Logs/j3media.log"), "StandardErrorPath");
    l_put(job, l_bool(0), "KeepAlive");
    l_put(job, l_bool(1), "RunAtLoad");
    l_put(job, l_bool(1), "LaunchOnlyOnce");
    return send(job, "SubmitJob");
}

int main(void)
{
    void *d = (void *)-2;
    const struct { void *to; const char *name; } g[] = {
        { &l_alloc, "launch_data_alloc" }, { &l_str, "launch_data_new_string" }, { &l_bool, "launch_data_new_bool" }, { &l_msg, "launch_msg" },
        { &l_put, "launch_data_dict_insert" }, { &l_set, "launch_data_array_set_index" }, { &l_type, "launch_data_get_type" },
        { &l_errno, "launch_data_get_errno" }, { &p_list, "proc_listallpids" }, { &p_name, "proc_name" } };
    int pid = 0, was = 0, seen = 0, up = 0, t, i;
    (void)unlink(UP_FILE);
    out = open("/var/log/j3mediad.log", 0x0209, 0644);          /* write, append, create */
    put("helper starts\n");
    for (i = 0; i < (int)(sizeof(g) / sizeof(g[0])); i++)
        if (!(*(void **)g[i].to = dlsym(d, g[i].name))) {
            put("missing "); put(g[i].name); put("\n");
            return 0;
        }
    usleep(WAIT_S * 1000000);
    (void)open("/var/mobile/Library/Logs/j3media.log", 0x0209, 0666);
    (void)chmod("/var/mobile/Library/Logs/j3media.log", 0666);
    put("service before:"); num(find());
    put("\nsubmit:"); num(submit()); put("\n");
    for (t = 0; t < WATCH_S; t++) {
        pid = find();
        if (pid != was) {
            put("second"); num(t); put(" service"); num(pid); put("\n");
            was = pid;
        }
        if (pid > 0)
            seen++;
        if (seen == UP_S && !up) {
            up = open(UP_FILE, 0x0601, 0644);           /* write, create, empty */
            if (up >= 0) (void)close(up);
            put("up\n");
            up = 1;
        }
        if ((seen && pid <= 0) || (!seen && t >= 30))
            break;                      /* it ended, or never came */
        usleep(up ? 5000000 : 1000000);
    }
    (void)unlink(UP_FILE);
    if (t >= WATCH_S)
        usleep(5000000);                /* SpringBoard lets go first */
    put(t >= WATCH_S ? "time is up" : seen ? "it ended" : "it never came");
    put("\nremove:"); num(send(l_str(LABEL), "RemoveJob")); put("\n");
    for (t = 0; t < 30 && (pid = find()) > 0; t++)
        usleep(1000000);
    put("service after:"); num(pid); put(" waited"); num(t); put("\n");
    return 0;
}
