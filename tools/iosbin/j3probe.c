/* Temporary SpringBoard dylib: device-lock/wipe and setup diagnostics (Run 131/133), plus
 * four behavior changes: the Run 134 boot-to-Setup fix (rep_lock_ui), the Run 135
 * launch watchdog extension (rep_wd_interval), the Run 136 telephony retry stop
 * (rep_ct_error) and the Run 138 profiled/identityservicesd reconnect stop
 * (stop_reconnect_loops, also used in Setup.app).  In Setup.app only, Run 139 limits
 * waits for services that are disabled on this port (rep_ac_wait, unstick_main).  Run 140
 * stops the idle auto-lock and background work that competes with Setup (rep_user_idle,
 * rep_autolaunch, rep_bb_load).
 * Logs directly to stderr (fd 2, already redirected to SpringBoard.log by launchd)
 * to avoid sandbox/file issues. */
typedef signed char BOOL;
typedef struct objc_class *Class;
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef struct objc_method *Method;
typedef struct objc_ivar *Ivar;
typedef void (*IMP)(void);

extern Class objc_getClass(const char *name);
extern Class object_getClass(id obj);
extern Class class_getSuperclass(Class cls);
extern const char *class_getName(Class cls);
extern SEL sel_registerName(const char *name);
extern Method class_getInstanceMethod(Class cls, SEL name);
extern Method class_getClassMethod(Class cls, SEL name);
extern IMP method_getImplementation(Method m);
extern IMP method_setImplementation(Method m, IMP imp);
extern Ivar class_getInstanceVariable(Class cls, const char *name);
extern long ivar_getOffset(Ivar ivar);
extern id object_getIvar(id obj, Ivar ivar);
extern void objc_msgSend(void);
extern long write(int fd, const void *buf, unsigned long n);
struct timeval { long tv_sec; int tv_usec; };
extern int gettimeofday(struct timeval *tv, void *tz);

static SEL S(const char *name) { return sel_registerName(name); }

static void wraw(const char *p, unsigned long n) { (void)write(2, p, n); }
static void wstr(const char *s)
{
    unsigned long n = 0;
    if (!s) s = "(null)";
    while (s[n]) n++;
    wraw(s, n);
}
static void whex(unsigned long v)
{
    static const char hx[] = "0123456789abcdef";
    char b[10];
    int i;
    b[0] = '0'; b[1] = 'x';
    for (i = 0; i < 8; i++) b[2 + i] = hx[(v >> ((7 - i) * 4)) & 15];
    wraw(b, 10);
}
static void wdec(unsigned long v)
{
    char b[20];
    int i = 19;
    b[i] = 0;
    if (!v) b[--i] = '0';
    while (v) { b[--i] = (char)('0' + (v % 10)); v /= 10; }
    wstr(b + i);
}
static void wmsg(const char *tag)
{
    wstr("[J3P] "); wstr(tag); wraw("\n", 1);
}
static void wkv(const char *tag, const char *k, unsigned long v)
{
    wstr("[J3P] "); wstr(tag); wstr(" "); wstr(k); wstr("="); wdec(v); wraw("\n", 1);
}
/* Marker with wall-clock seconds, so stage durations can be read from the log. */
static void wtime(const char *tag)
{
    struct timeval tv = { 0, 0 };
    gettimeofday(&tv, 0);
    wkv(tag, "t", (unsigned long)tv.tv_sec);
    {
        extern unsigned long long mach_absolute_time(void);
        wkv(tag, "ms", (unsigned long)((mach_absolute_time() * 1000ULL) >> 15));     /* 32768 Hz clock */
    }
}
static void wcls(const char *tag, id obj)
{
    wstr("[J3P] "); wstr(tag); wstr(" cls=");
    wstr(obj ? class_getName(object_getClass(obj)) : "nil");
    wraw("\n", 1);
}
static void wselhook(const char *tag, const char *cls, const char *sel, const char *res)
{
    wstr("[J3P] "); wstr(tag); wstr(" "); wstr(cls); wstr(" "); wstr(sel);
    wstr(" -> "); wstr(res); wraw("\n", 1);
}

static id m0(id o, const char *sel)
{
    if (!o) return 0;
    return ((id (*)(id, SEL))objc_msgSend)(o, S(sel));
}
static id m1(id o, const char *sel, id a)
{
    if (!o) return 0;
    return ((id (*)(id, SEL, id))objc_msgSend)(o, S(sel), a);
}
static BOOL mb0(id o, const char *sel)
{
    if (!o) return 0;
    return ((BOOL (*)(id, SEL))objc_msgSend)(o, S(sel));
}
static int responds(id o, const char *sel)
{
    if (!o) return 0;
    return ((BOOL (*)(id, SEL, SEL))objc_msgSend)(o, S("respondsToSelector:"), S(sel)) ? 1 : 0;
}
static const char *tostr(id o)
{
    id d;
    const char *p;
    if (!o) return "nil";
    d = m0(o, "description");
    if (!d) return "(no-desc)";
    p = ((const char *(*)(id, SEL))objc_msgSend)(d, S("UTF8String"));
    return p ? p : "(no-utf8)";
}
static Ivar find_ivar(Class c, const char *name)
{
    while (c) {
        Ivar iv = class_getInstanceVariable(c, name);
        if (iv) return iv;
        c = class_getSuperclass(c);
    }
    return 0;
}
static unsigned long bivar(id obj, const char *name)
{
    Ivar iv;
    if (!obj) return 0xffffffffUL;
    iv = find_ivar(object_getClass(obj), name);
    if (!iv) return 0xfffffffeUL;
    return *(unsigned char *)((char *)obj + ivar_getOffset(iv));
}
static void wkey(id dict, const char *key)
{
    Class ns = objc_getClass("NSString");
    id ks, v;
    if (!dict || !ns) { wstr(" "); wstr(key); wstr("=<nodict>"); return; }
    ks = ((id (*)(id, SEL, const char *))objc_msgSend)((id)ns, S("stringWithUTF8String:"), key);
    v = m1(dict, "objectForKey:", ks);
    wstr(" "); wstr(key); wstr("="); wstr(tostr(v));
}
static void wstate(id dict, const char *tag)
{
    wstr("[J3P] "); wstr(tag);
    wkey(dict, "fa"); wkey(dict, "sw"); wkey(dict, "boff"); wkey(dict, "ls");
    wraw("\n", 1);
}
static void wsecurity(const char *tag)
{
    static const char *names[] = {
        "isPendingDeviceWipe", "isDeviceWipeEnabled",
        "isBlockedForPasscode", "numberOfFailedPasscodeAttempts"
    };
    Class cls = objc_getClass("SBSecurityDefaults");
    id obj;
    unsigned long i;
    wstr("[J3P] "); wstr(tag);
    if (!cls) { wstr(" no-SBSecurityDefaults\n"); return; }
    obj = m0(m0((id)cls, "alloc"), "init");
    if (!obj) { wstr(" init-failed\n"); return; }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (responds(obj, names[i])) {
            id v = m0(obj, names[i]);
            wstr(" "); wstr(names[i]); wstr("=");
            if (!v) {
                wstr("nil");
            } else {
                wstr(tostr(v));
                if (responds(v, "boolValue"))
                    wkv("bool", names[i], mb0(v, "boolValue") ? 1UL : 0UL);
            }
        } else {
            wstr(" "); wstr(names[i]); wstr("=<nosel>");
        }
    }
    wraw("\n", 1);
}

#define ORIG(name, type) static type orig_##name
typedef id (*sel_fn_t)(id, SEL);
typedef void (*void_fn_t)(id, SEL);
typedef void (*void1_fn_t)(id, SEL, id);
typedef void (*voidu_fn_t)(id, SEL, unsigned int);
typedef id (*init_fn_t)(id, SEL);
typedef void (*refresh_fn_t)(id, SEL, id, unsigned int);
typedef BOOL (*bool_fn_t)(id, SEL);
typedef BOOL (*bool_uint_fn_t)(id, SEL, unsigned int);
typedef void (*void_bool_fn_t)(id, SEL, BOOL);
typedef void (*void_ptr_fn_t)(id, SEL, unsigned char *);
typedef id (*id_fn_t)(id, SEL);

ORIG(select_model, sel_fn_t);
static id rep_select_model(id self, SEL cmd)
{
    id r;
    wmsg("selectModel enter");
    r = orig_select_model(self, cmd);
    wcls("selectModel result", r);
    return r;
}

ORIG(sb_init, init_fn_t);
static id rep_sb_init(id self, SEL cmd)
{
    id r;
    wmsg("sb_init enter");
    r = orig_sb_init(self, cmd);
    wstr("[J3P] sb_init done ret="); whex((unsigned long)r); wraw("\n", 1);
    return r;
}

ORIG(wipe_req, void1_fn_t);
static void rep_wipe_req(id self, SEL cmd, id model)
{
    wmsg("WIPE_REQ enter");
    wcls("WIPE_REQ model", model);
    if (model)
        wkv("WIPE_REQ model", "pendingWipe", bivar(model, "_pendingWipe"));
    wsecurity("WIPE_REQ security");
    orig_wipe_req(self, cmd, model);
    wmsg("WIPE_REQ exit");
}

ORIG(sb_wipe, void_fn_t);
static void rep_sb_wipe(id self, SEL cmd)
{
    wmsg("SB_WIPE enter");
    wsecurity("SB_WIPE security");
    orig_sb_wipe(self, cmd);
    wmsg("SB_WIPE exit");
}

ORIG(wipe_now, void_fn_t);
static void rep_wipe_now(id self, SEL cmd)
{
    wmsg("WIPE_NOW enter");
    orig_wipe_now(self, cmd);
    wmsg("WIPE_NOW exit");
}

ORIG(begin_reset, void_fn_t);
static void rep_begin_reset(id self, SEL cmd)
{
    wmsg("BEGIN_RESET enter");
    orig_begin_reset(self, cmd);
    wmsg("BEGIN_RESET exit");
}

ORIG(begin_resetting, voidu_fn_t);
static void rep_begin_resetting(id self, SEL cmd, unsigned int arg)
{
    wkv("BEGIN_RESETTING enter", "arg", arg);
    orig_begin_resetting(self, cmd, arg);
    wmsg("BEGIN_RESETTING exit");
}

ORIG(keybag_changed, voidu_fn_t);
static void rep_keybag_changed(id self, SEL cmd, unsigned int state)
{
    wkv("KEYBAG_CHANGED enter", "state", state);
    orig_keybag_changed(self, cmd, state);
}

ORIG(jd_load, void_fn_t);
static void rep_jd_load(id self, SEL cmd)
{
    wkv("JD_LOAD enter", "pendingWipe", bivar(self, "_pendingWipe"));
    orig_jd_load(self, cmd);
    wkv("JD_LOAD exit", "pendingWipe", bivar(self, "_pendingWipe"));
    wsecurity("JD_LOAD security");
}

ORIG(jd_eval, void_fn_t);
static void rep_jd_eval(id self, SEL cmd)
{
    wkv("JD_EVAL enter", "pendingWipe", bivar(self, "_pendingWipe"));
    orig_jd_eval(self, cmd);
    wkv("JD_EVAL exit", "pendingWipe", bivar(self, "_pendingWipe"));
}

ORIG(sep_refresh, refresh_fn_t);
static void rep_sep_refresh(id self, SEL cmd, id state, unsigned int notify)
{
    wmsg("SEP_REFRESH enter");
    wstate(state, "SEP_REFRESH state");
    wkv("SEP_REFRESH enter", "pendingWipe", bivar(self, "_pendingWipe"));
    orig_sep_refresh(self, cmd, state, notify);
    wkv("SEP_REFRESH exit", "pendingWipe", bivar(self, "_pendingWipe"));
}

ORIG(edu_refresh, refresh_fn_t);
static void rep_edu_refresh(id self, SEL cmd, id state, unsigned int notify)
{
    wmsg("EDU_REFRESH enter");
    wstate(state, "EDU_REFRESH state");
    wkv("EDU_REFRESH enter", "pendingWipe", bivar(self, "_pendingWipe"));
    orig_edu_refresh(self, cmd, state, notify);
    wkv("EDU_REFRESH exit", "pendingWipe", bivar(self, "_pendingWipe"));
}

ORIG(setup_update, bool_fn_t);
/* Run 149: go to the lock and home screen instead of Setup.  Setup cannot finish without a network
 * and activation, and mobileactivationd is disabled, so lockdownd has no ActivationState.  SpringBoard
 * asks two questions: updateInSetupMode (is Setup needed?) and SBLockdownManager (is the device
 * activated?).  Answer both here; nothing on disk changes.  Set to 0 to get Setup back. */
#define J3_SKIP_SETUP 1
#define LOCKDOWN_ACTIVATED 3        /* what _setupActivationState stores for "Activated" */
typedef int (*int_fn_t)(id, SEL);
ORIG(ld_state, int_fn_t);
ORIG(ld_bricked, bool_fn_t);
static int rep_ld_state(id self, SEL cmd)
{
    (void)self; (void)cmd;
    return LOCKDOWN_ACTIVATED;
}
static BOOL rep_ld_bricked(id self, SEL cmd)
{
    (void)self; (void)cmd;
    return 0;
}

static BOOL rep_setup_update(id self, SEL cmd)
{
#if J3_SKIP_SETUP
    static int said;
    (void)cmd;
    if (!said) { said = 1; wtime("SETUP skipped"); }
    ((void (*)(id, SEL, BOOL))objc_msgSend)(self, S("_setInSetupMode:"), 0);
    return 0;
#endif
    static int last = -1;
    BOOL r;
    wmsg("SETUP_UPDATE enter");
    r = orig_setup_update(self, cmd);
    if ((int)r != last) {
        last = (int)r;
        wkv("SETUP_UPDATE result", "inSetupMode", r ? 1UL : 0UL);
    }
    return r;
}

ORIG(setup_is, bool_fn_t);
static BOOL rep_setup_is(id self, SEL cmd)
{
    static int last = -1;
    BOOL r = orig_setup_is(self, cmd);
    if ((int)r != last) {
        last = (int)r;
        wkv("SETUP_IS result", "inSetupMode", r ? 1UL : 0UL);
    }
    return r;
}

ORIG(setup_set, void_bool_fn_t);
static void rep_setup_set(id self, SEL cmd, BOOL arg)
{
    wkv("SETUP_SET enter", "arg", arg ? 1UL : 0UL);
    orig_setup_set(self, cmd, arg);
    wkv("SETUP_SET exit", "arg", arg ? 1UL : 0UL);
}

ORIG(setup_app, id_fn_t);
static id rep_setup_app(id self, SEL cmd)
{
    id r;
    wmsg("SETUP_APP enter");
    r = orig_setup_app(self, cmd);
    wcls("SETUP_APP result", r);
    if (r) {
        id bid = m0(r, "bundleIdentifier");
        wstr("[J3P] SETUP_APP id="); wstr(tostr(bid)); wraw("\n", 1);
    }
    return r;
}

ORIG(app_did_finish, void1_fn_t);
static void rep_app_did_finish(id self, SEL cmd, id arg)
{
    wmsg("APP_DID_FINISH enter");
    orig_app_did_finish(self, cmd, arg);
    wmsg("APP_DID_FINISH exit");
}

ORIG(perform_deferred, void_fn_t);
static void rep_perform_deferred(id self, SEL cmd)
{
    wmsg("PERFORM_DEFERRED enter");
    orig_perform_deferred(self, cmd);
    wmsg("PERFORM_DEFERRED exit");
}

static int in_boot_transition;

ORIG(transition_boot, void_ptr_fn_t);
static void rep_transition_boot(id self, SEL cmd, unsigned char *arg)
{
    wkv("TRANSITION_BOOT enter", "arg", arg ? (unsigned long)*arg : 0x100UL);
    wtime("TRANSITION_BOOT enter");
#if J3_SKIP_SETUP
    {
        /* Setup restarted SpringBoard for a language change in Run 148 and saved
         * SBLanguageRestartForSetup.  Only a finished Setup clears it, and while it is set this
         * method shows the home screen without locking (Runs 149-153). */
        id d = m0(m0((id)objc_getClass("SBDefaults"), "localDefaults"), "bootDefaults");
        id key = ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"),
                     S("stringWithUTF8String:"), "SBLanguageRestartForSetup");
        id ud = m0((id)objc_getClass("NSUserDefaults"), "standardUserDefaults");
        BOOL can = responds(d, "isRestartForLanguageSetup"), left = can && mb0(d, "isRestartForLanguageSetup");
        wkv("LOCK leftover language restart", "set", can ? (left ? 1UL : 0UL) : 0xffUL);
        if (left && responds(d, "setRestartForLanguageSetup:"))
            ((void (*)(id, SEL, BOOL))objc_msgSend)(d, S("setRestartForLanguageSetup:"), 0);
        if (left && mb0(d, "isRestartForLanguageSetup") && ud && key) {
            wmsg("LOCK removing the saved value");
            ((void (*)(id, SEL, id))objc_msgSend)(ud, S("removeObjectForKey:"), key);
        }
        if (left) wkv("LOCK leftover language restart", "now", mb0(d, "isRestartForLanguageSetup") ? 1UL : 0UL);
    }
#endif
    in_boot_transition = 1;
    orig_transition_boot(self, cmd, arg);
    in_boot_transition = 0;
    wtime("TRANSITION_BOOT exit");
    wkv("TRANSITION_BOOT exit", "arg", arg ? (unsigned long)*arg : 0x100UL);
}

/* Run 134 fix.  On a normal boot in setup mode, _transitionToBootDestination: calls
 * lockUIFromSource:7 *before* it requests the Setup.app transition.  Building the lock
 * screen (media controls, notification center, camera, wallpaper) on the software renderer
 * keeps the main thread busy for minutes, so the Setup request is never reached.
 * SpringBoard's own user-switch branch goes to the same request without locking; do that
 * here.  Every other lock request, and any boot not in setup mode, is passed through. */
#define LOCK_SOURCE_BOOT 7
typedef void (*lock_fn_t)(id, SEL, int, id);
ORIG(lock_ui, lock_fn_t);
static void rep_lock_ui(id self, SEL cmd, int source, id options)
{
    if (in_boot_transition && source == LOCK_SOURCE_BOOT) {
        id mgr = m0((id)objc_getClass("SBSetupManager"), "sharedInstance");
        id apps = m0((id)objc_getClass("SBApplicationController"), "sharedInstance");
        if (mb0(mgr, "isInSetupMode") && m0(apps, "setupApplication")) {
            wtime("LOCK_UI skipped (boot to Setup)");
            return;
        }
    }
    wkv("LOCK_UI enter", "source", (unsigned long)source);
    orig_lock_ui(self, cmd, source, options);
    wtime("LOCK_UI exit");
}

/* Run 135 fix.  FrontBoard kills an app that has not finished launching in time; Setup.app
 * got 20 s, far too little for one CPU and software rendering.  Raise the limit for launch
 * and scene events.  Exit watchdogs and "no watchdog" (negative) results are untouched. */
/* Run 136: 600 s was still too short.  The launch and scene-create limits share one budget
 * and Setup was killed after 32 s + 568 s, so two hours were allowed.
 * Run 220: the phone is fast enough now, and in Run 219 Music hung and iOS waited for it with every unlock, showing only the
 * wallpaper.  Now 60 s to start (Apple: 20), 20 s to answer later (Apple: 10); then iOS closes the app and writes a report. */
#define WD_MIN_SECONDS (ctx.event == 3 ? 20.0 : 60.0)
struct wd_context { int event; id transition; id settings; }; /* 1 launch, 2 create, 3 update, 4 exit */
typedef double (*wd_fn_t)(id, SEL, id, struct wd_context);
ORIG(wd_interval, wd_fn_t);
static double rep_wd_interval(id self, SEL cmd, id proc, struct wd_context ctx)
{
    double r = orig_wd_interval(self, cmd, proc, ctx);
    if (ctx.event >= 1 && ctx.event <= 3 && r >= 0.0 && r < WD_MIN_SECONDS) {
        wkv("WATCHDOG raised", "event", (unsigned long)ctx.event);
        wkv("WATCHDOG raised", "stock_seconds", (unsigned long)(int)r);
        r = WD_MIN_SECONDS;
    }
    return r;
}

/* Run 136 fix.  This port has no CommCenter, so every CoreTelephony query fails.  The stock
 * handler only logs and schedules SBTelephonyDaemonRestartHandler, which repeats the queries
 * and rebuilds the status bar and lock screen, fails again and reschedules itself for ever.
 * Do not schedule the retry.  (Run 136 showed this loop was not the main CPU user.)
 * Remove this hook if CommCenter is ever enabled. */
struct ct_error { int domain; int code; };
typedef void (*ct_err_fn_t)(id, SEL, struct ct_error);
ORIG(ct_error, ct_err_fn_t);
static void rep_ct_error(id self, SEL cmd, struct ct_error e)
{
    static unsigned long n;
    (void)self; (void)cmd; (void)orig_ct_error;
    if (n++ == 0) {
        wkv("CT_ERROR retry disabled", "domain", (unsigned long)e.domain);
        wkv("CT_ERROR retry disabled", "code", (unsigned long)e.code);
    }
}

/* Where an app transition gets to, and when the boot logo overlay is dismissed.
 * SpringBoard removes the logo from -[SBToAppsWorkspaceTransaction _didComplete]. */
static void wstep(const char *tag, id obj)
{
    wstr("[J3P] "); wstr(tag); wstr(" cls=");
    wstr(obj ? class_getName(object_getClass(obj)) : "nil"); wraw("\n", 1);
    wtime(tag);
}
typedef void (*void0_step_fn_t)(id, SEL);
#define STEP_HOOK(name, tag) \
    ORIG(name, void0_step_fn_t); \
    static void rep_##name(id self, SEL cmd) \
    { wstep(tag " enter", self); orig_##name(self, cmd); wtime(tag " exit"); }
STEP_HOOK(tx_begin, "TX_BEGIN")
STEP_HOOK(tx_sync, "TX_SCENE_SYNC")
STEP_HOOK(tx_kick, "TX_KICKOFF_ANIM")
STEP_HOOK(tx_anim, "TX_BEGIN_ANIM")
STEP_HOOK(tx_done, "TX_DID_COMPLETE")
STEP_HOOK(ov_dismiss, "OVERLAY_DISMISS")
ORIG(ov_dismiss_anim, void1_fn_t);
static void rep_ov_dismiss_anim(id self, SEL cmd, id settings)
{
    wtime("OVERLAY_DISMISS_ANIM");
    orig_ov_dismiss_anim(self, cmd, settings);
}
ORIG(ws_watchdog, void1_fn_t);
static void rep_ws_watchdog(id self, SEL cmd, id wd)
{
    wtime("WORKSPACE_WATCHDOG fired");
    orig_ws_watchdog(self, cmd, wd);
}

/* Setup.app launch progress. */
typedef BOOL (*request_fn_t)(id, SEL, unsigned int, id, id);
ORIG(request, request_fn_t);
static BOOL rep_request(id self, SEL cmd, unsigned int opts, id builder, id validator)
{
    BOOL r;
    wtime("REQUEST enter");
    r = orig_request(self, cmd, opts, builder, validator);
    wkv("REQUEST result", "ok", r ? 1UL : 0UL);
    return r;
}

static void wapp(const char *tag, id app)
{
    wstr("[J3P] "); wstr(tag); wstr(" id=");
    wstr(tostr(m0(app, "bundleIdentifier"))); wraw("\n", 1);
    wtime(tag);
}

static volatile unsigned launch_look;        /* log what the cores do this many times, every 100 ms */
ORIG(will_launch, void1_fn_t);
static void rep_will_launch(id self, SEL cmd, id proc)
{
    /* who asked: return addresses up our own stack (MobileMail, Run 141) */
    const unsigned *fp = __builtin_frame_address(0);
    int i;
    wapp("PROC_WILL_LAUNCH", self);
    launch_look = 25;
    wstr("[J3P] LAUNCH_BT proc="); wstr(tostr(proc));
    for (i = 0; i < 24 && fp; i++) {
        const unsigned *up = (const unsigned *)fp[0];
        wstr(" "); whex(fp[1]);
        if (up <= fp || (unsigned)up - (unsigned)fp > 0x8000u || ((unsigned)up & 3u)) break;
        fp = up;
    }
    wraw("\n", 1);
    orig_will_launch(self, cmd, proc);
}

static volatile unsigned launch_watch;       /* log storage use at this many samples after a launch */
ORIG(did_launch, void1_fn_t);
static void rep_did_launch(id self, SEL cmd, id proc)
{
    wapp("PROC_DID_LAUNCH", self);
    launch_watch = 12;
    orig_did_launch(self, cmd, proc);
}

/* The app has answered its first scene update: iOS now shows it instead of its saved picture. */
typedef void (*app_ready_fn_t)(id, SEL, id, unsigned);
ORIG(app_ready, app_ready_fn_t);
static void rep_app_ready(id self, SEL cmd, id scene, unsigned transaction)
{
    wapp("APP_READY", self);
    orig_app_ready(self, cmd, scene, transaction);
}

typedef void (*void2_fn_t)(id, SEL, id, id);
ORIG(proc_exit, void2_fn_t);
static void rep_proc_exit(id self, SEL cmd, id proc, id ctx)
{
    wstr("[J3P] PROC_EXIT proc="); wstr(tostr(proc));
    wstr(" ctx="); wstr(tostr(ctx)); wraw("\n", 1);
    orig_proc_exit(self, cmd, proc, ctx);
}

ORIG(maybe_buddy, void_bool_fn_t);
static void rep_maybe_buddy(id self, SEL cmd, BOOL arg)
{
    wkv("MAYBE_BUDDY enter", "arg", arg ? 1UL : 0UL);
    orig_maybe_buddy(self, cmd, arg);
    wmsg("MAYBE_BUDDY exit");
}

ORIG(activation_changed, void1_fn_t);
static void rep_activation_changed(id self, SEL cmd, id arg)
{
    wmsg("ACTIVATION_CHANGED enter");
    orig_activation_changed(self, cmd, arg);
    wmsg("ACTIVATION_CHANGED exit");
}

typedef BOOL (*launch_fn_t)(id, SEL, id, BOOL);
ORIG(launch_app, launch_fn_t);
static BOOL rep_launch_app(id self, SEL cmd, id ident, BOOL susp)
{
    BOOL r;
    wstr("[J3P] LAUNCH_APP "); wstr(tostr(ident));
    wkv(" LAUNCH_APP susp", "susp", susp ? 1UL : 0UL);
    r = orig_launch_app(self, cmd, ident, susp);
    wkv(" LAUNCH_APP result", "ok", r ? 1UL : 0UL);
    return r;
}

/* MediaLibrary diagnostics: only installed if MusicLibrary is loaded. */
ORIG(ml3_willopen, void1_fn_t);
static void rep_ml3_willopen(id self, SEL cmd, id conn)
{
    wmsg("ML3_WILLOPEN enter");
    if (conn) {
        id p = m0(conn, "databasePath");
        wstr("[J3P] ML3_WILLOPEN path="); wstr(tostr(p)); wraw("\n", 1);
    }
    orig_ml3_willopen(self, cmd, conn);
    wmsg("ML3_WILLOPEN exit");
}

ORIG(ml3_open, bool_fn_t);
static BOOL rep_ml3_open(id self, SEL cmd)
{
    BOOL r;
    wmsg("ML3_OPEN enter");
    r = orig_ml3_open(self, cmd);
    wkv("ML3_OPEN result", "ok", r ? 1UL : 0UL);
    return r;
}

ORIG(ml3_openflags, bool_uint_fn_t);
static BOOL rep_ml3_openflags(id self, SEL cmd, unsigned int flags)
{
    BOOL r;
    wkv("ML3_OPENFLAGS enter", "flags", flags);
    r = orig_ml3_openflags(self, cmd, flags);
    wkv("ML3_OPENFLAGS result", "ok", r ? 1UL : 0UL);
    return r;
}

ORIG(ml3_handleopen, bool_uint_fn_t);
static BOOL rep_ml3_handleopen(id self, SEL cmd, unsigned int code)
{
    BOOL r;
    wkv("ML3_HANDLEOPEN enter", "code", code);
    r = orig_ml3_handleopen(self, cmd, code);
    wkv("ML3_HANDLEOPEN result", "ret", r ? 1UL : 0UL);
    return r;
}

ORIG(ml3_writable, bool_fn_t);
static BOOL rep_ml3_writable(id self, SEL cmd)
{
    BOOL r;
    wmsg("ML3_WRITABLE enter");
    r = orig_ml3_writable(self, cmd);
    wkv("ML3_WRITABLE result", "ok", r ? 1UL : 0UL);
    return r;
}

ORIG(ml3_fileexists, bool_fn_t);
static BOOL rep_ml3_fileexists(id self, SEL cmd)
{
    BOOL r;
    wmsg("ML3_FILEEXISTS enter");
    r = orig_ml3_fileexists(self, cmd);
    wkv("ML3_FILEEXISTS result", "ok", r ? 1UL : 0UL);
    return r;
}

/* Run 176: without mediaserverd there is no AVController, and SpringBoard ends itself with "Failed to create AVController"
 * when a timer runs out.  Stay silent instead; stopSound: does nothing for a sound that is not playing. */
typedef void (*play_av_fn_t)(id, SEL, id, id);
ORIG(play_av, play_av_fn_t);
static volatile int av_ready;            /* SpringBoard: the sound service answers (av_watch) */
static void rep_play_av(id self, SEL cmd, id item, id sound)
{
    if (av_ready) {
        orig_play_av(self, cmd, item, sound);
        return;
    }
    wmsg("SOUND skipped: no sound service");
}

static void install_inst(const char *clsname, const char *selname, IMP repl, IMP *orig)
{
    Class cls = objc_getClass(clsname);
    Method m;
    if (!cls) { wselhook("HOOK", clsname, selname, "no-class"); return; }
    m = class_getInstanceMethod(cls, S(selname));
    if (!m) { wselhook("HOOK", clsname, selname, "no-method"); return; }
    *orig = method_getImplementation(m);
    method_setImplementation(m, repl);
    wselhook("HOOK", clsname, selname, "ok");
}
static void install_class(const char *clsname, const char *selname, IMP repl, IMP *orig)
{
    Class cls = objc_getClass(clsname);
    Method m;
    if (!cls) { wselhook("HOOKC", clsname, selname, "no-class"); return; }
    m = class_getClassMethod(cls, S(selname));
    if (!m) { wselhook("HOOKC", clsname, selname, "no-method"); return; }
    *orig = method_getImplementation(m);
    method_setImplementation(m, repl);
    wselhook("HOOKC", clsname, selname, "ok");
}

/* Run 138: profiled and identityservicesd are disabled on this port, so every connection to
 * them fails at once.  MCProfileConnection reconnects from its invalidation handler and
 * IDSDaemonController reconnects on the next message, both with no delay; the Run 137 samples
 * showed SpringBoard spending most of its CPU time there.
 * MCProfileConnection: only the two invalidation handlers use these methods, so skipping them
 * leaves the invalid connection in place and later calls get an error from it.
 * IDSDaemonController: both methods already return early when isNonUIInstall is set; do that. */
ORIG(mc_reconnect, void0_step_fn_t);
ORIG(mc_reconnect_pub, void0_step_fn_t);
static void rep_mc_reconnect(id self, SEL cmd)
{
    static unsigned long n;
    (void)self; (void)cmd;
    if (n++ == 0) wtime("MC_RECONNECT skipped");
}
static void rep_mc_reconnect_pub(id self, SEL cmd)
{
    static unsigned long n;
    (void)self; (void)cmd;
    if (n++ == 0) wtime("MC_RECONNECT_PUBLIC skipped");
}
typedef void (*ids_connect_fn_t)(id, SEL, BOOL, id, id, unsigned int);
ORIG(ids_connect, ids_connect_fn_t);
ORIG(ids_block, void0_step_fn_t);
static void rep_ids_connect(id self, SEL cmd, BOOL launch, id services, id commands, unsigned int caps)
{
    static unsigned long n;
    (void)self; (void)cmd; (void)launch; (void)services; (void)commands; (void)caps;
    if (n++ == 0) wtime("IDS_CONNECT skipped");
}
static void rep_ids_block(id self, SEL cmd)
{
    static unsigned long n;
    (void)self; (void)cmd;
    if (n++ == 0) wtime("IDS_BLOCK_UNTIL_CONNECTED skipped");
}
/* Safe to call again: a framework may be loaded after the constructor has run. */
/* Run 148: mediaserverd is disabled on this port.  sharedAVSystemController then tries to create the
 * controller 25 times, sleeping 0.25 s before each, returns nil and does not remember that, so every
 * caller waits again (42 of 45 main thread samples in Run 147's first 420 s).  Try once; after a
 * failure return the same nil at once.  Until Run 231 it looked again after a minute; not while the sound
 * service is only being tested (Run 232, j3mediad.c), because SpringBoard could wait for it and hang.
 * Run 238: j3mediad says with a file when the service runs.  A thread of its own then makes the controller, and only when that worked may
 * SpringBoard have it.  It is told with the note that iOS sends when the service has ended: SpringBoard then signs up again for changes
 * of volume, routes and so on, which did not work while it had no controller. */
extern int access(const char *, int);
extern void *dlsym(void *, const char *);
#define UP_FILE "/var/log/j3media.up"
ORIG(av_shared, sel_fn_t);
static id rep_av_shared(id self, SEL cmd)
{
    static volatile long failed_at;
    static volatile unsigned long skipped;
    struct timeval tv = { 0 };
    id o;
    gettimeofday(&tv, 0);
    if (av_ready)
        return orig_av_shared(self, cmd);
    if (failed_at || !access(UP_FILE, 0)) {             /* the service is there, but av_watch is not done yet */
        skipped++;
        return 0;
    }
    o = m0(m0(self, "alloc"), "init");
    if (o) {
        failed_at = 0;
        m0(o, "release");
        return orig_av_shared(self, cmd);
    }
    gettimeofday(&tv, 0);
    failed_at = tv.tv_sec;
    wtime("AV_CONTROLLER unavailable");
    wkv("AV_CONTROLLER", "skipped", skipped);
    return 0;
}

/* This phone has no ringer switch, and iOS took that for "silent" (Run 238): no lock click, no charging chime.  Always "ring". */
typedef void (*set_bool_fn_t)(id, SEL, BOOL);
ORIG(ringer, set_bool_fn_t);
static void rep_ringer(id self, SEL cmd, BOOL muted)
{
    wkv("RINGER", "asked for silent", (unsigned long)(muted & 0xff));
    orig_ringer(self, cmd, 0);
}
/* Holding Home starts Voice Control once there is sound; its view does not exist here and SpringBoard ended (Run 238). */
ORIG(voice, bool_fn_t);
static BOOL rep_voice(id self, SEL cmd) { (void)self; (void)cmd; wmsg("VOICE CONTROL skipped"); return 0; }

/* Run 241: which short sounds SpringBoard asks for (1100 lock, 1106 charger).  Its import pointer is changed only
 * if the code in front of it is the one that was read on the Mac. */
static void (*orig_sys_sound)(unsigned);
static void rep_sys_sound(unsigned what)
{
    wkv("SYSTEM SOUND", "asked", what);
    wtime("SYSTEM SOUND");
    orig_sys_sound(what);
}
static void watch_sys_sounds(void)
{
    const char *(*name)(unsigned) = (const char *(*)(unsigned))dlsym((void *)-2, "_dyld_get_image_name");
    long (*slide)(unsigned) = (long (*)(unsigned))dlsym((void *)-2, "_dyld_get_image_vmaddr_slide");
    const char *n = name ? name(0) : 0;
    const unsigned *stub;
    unsigned long at = 0;
    if (!slide || !n) return;
    while (n[at]) at++;
    if (at < 12 || n[at - 12] != '/' || n[at - 11] != 'S' || n[at - 1] != 'd') return;      /* .../SpringBoard */
    stub = (const unsigned *)(0x4aac4cul + (unsigned long)slide(0));
    orig_sys_sound = (void (*)(unsigned))dlsym((void *)-2, "AudioServicesPlaySystemSound");
    if (!orig_sys_sound || stub[0] != 0xe59fc004u || stub[1] != 0xe08fc00cu || stub[2] != 0xe59cf000u || stub[3] != 0x11b46cu) {
        wmsg("SYSTEM SOUND not watched");
        return;
    }
    *(void (**)(unsigned))((unsigned long)stub + 12 + stub[3]) = rep_sys_sound;
    wmsg("SYSTEM SOUND watched");
}
ORIG(lock_sound, bool_fn_t);
static BOOL rep_lock_sound(id self, SEL cmd)
{
    BOOL r = orig_lock_sound(self, cmd);
    wkv("LOCK SOUND", "setting", (unsigned long)(r & 0xff));
    return r;
}

/* Control Center hides its volume slider when this says no (seen in Run 239). */
ORIG(vol_there, bool_fn_t);
static BOOL rep_vol_there(id self, SEL cmd)
{
    static int said = -1;
    int r = orig_vol_there(self, cmd) != 0;
    if (r != said) wkv("VOLUME control", "iOS says", (unsigned long)r);
    said = r;
    return av_ready ? 1 : (BOOL)r;
}

static void av_tell(void *what)
{
    id *name = (id *)dlsym((void *)-2, "AVSystemController_ServerConnectionDiedNotification");
    id c = av_ready ? orig_av_shared((id)objc_getClass("AVSystemController"), sel_registerName("sharedAVSystemController")) : 0;
    (void)what;
    wtime(av_ready ? "SOUND SpringBoard connects" : "SOUND SpringBoard lets go");
    if (name && *name)
        ((void (*)(id, SEL, id, id))objc_msgSend)(m0((id)objc_getClass("NSNotificationCenter"), "defaultCenter"),
            sel_registerName("postNotificationName:object:"), *name, c);
    if (av_ready && orig_ringer)
        rep_ringer(m0((id)objc_getClass("SBMediaController"), "sharedInstance"), sel_registerName("setRingerMuted:"), 0);
    wtime("SOUND SpringBoard told");
}
extern int usleep(unsigned int us);
static void (*av_after)(unsigned long long, void *, void *, void (*)(void *));
static void *av_main;
static void *av_watch(void *arg)
{
    int up, tries = 0;
    (void)arg;
    for (;; usleep(av_ready ? 10000000 : 2000000)) {
        up = !access(UP_FILE, 0);
        if (up == av_ready || (up && tries >= 5) || !orig_av_shared)
            continue;
        if (up) {
            id c;
            tries++;
            wtime("SOUND service is up");
            c = orig_av_shared((id)objc_getClass("AVSystemController"), sel_registerName("sharedAVSystemController"));
            wkv("SOUND", "controller", c != 0);
            if (!c)
                continue;
        }
        av_ready = up;
        av_after(0, av_main, 0, av_tell);
    }
    return 0;
}

/* Run 150: pkd is disabled on this port, so the search for Notification Centre widgets fails at once,
 * and its completion block starts the next search on the main queue with no delay.  In Run 149
 * SpringBoard used most of the CPU for the whole run, with this in the samples.  Do not search. */
ORIG(nc_discover, void0_step_fn_t);
static void rep_nc_discover(id self, SEL cmd)
{
    static unsigned long n;
    (void)self; (void)cmd;
    if (n++ == 0) wtime("WIDGET_SEARCH skipped");
}

static void stop_reconnect_loops(void)
{
    if (!orig_nc_discover && objc_getClass("NCWidgetDataSourceManager"))
        install_inst("NCWidgetDataSourceManager", "_beginContinuousPlugInDiscovery", (IMP)rep_nc_discover, (IMP *)&orig_nc_discover);
    if (!orig_av_shared && objc_getClass("AVSystemController"))
        install_class("AVSystemController", "sharedAVSystemController", (IMP)rep_av_shared, (IMP *)&orig_av_shared);
    if (!orig_mc_reconnect && objc_getClass("MCProfileConnection")) {
        install_inst("MCProfileConnection", "_createAndResumeXPCConnection", (IMP)rep_mc_reconnect, (IMP *)&orig_mc_reconnect);
        install_inst("MCProfileConnection", "_createAndResumePublicXPCConnection", (IMP)rep_mc_reconnect_pub, (IMP *)&orig_mc_reconnect_pub);
    }
    if (!orig_ids_connect && objc_getClass("IDSDaemonController")) {
        install_inst("IDSDaemonController", "_connectToDaemonWithLaunch:services:commands:capabilities:", (IMP)rep_ids_connect, (IMP *)&orig_ids_connect);
        install_inst("IDSDaemonController", "blockUntilConnected", (IMP)rep_ids_block, (IMP *)&orig_ids_block);
    }
}

/* Run 140, SpringBoard only.  All three are temporary.
 * rep_user_idle: there is no touch driver, so iOS sees no user activity and locks about 4.5
 * minutes after Setup appears, which stops its animation.  Every idle dim/lock path starts here.
 * Remove once touch works.
 * rep_autolaunch: do not start Mail (52 s of CPU in Run 139) and similar apps at boot.
 * rep_bb_load: do not load the notification plug-ins (Calendar, Weather, Photos and so on);
 * most of the services behind them are disabled.  Remove both when the port is fast enough. */
ORIG(user_idle, void0_step_fn_t);
/* Words from tools/xnushim_j3/disp.c: magic, dark, times off, times on again, requests, empty frames. */
#define DISP_WORDS ((const volatile unsigned *)0xffff4d40u)
static int disp_ok(void) { return DISP_WORDS[0] == 0x4a334453u; }
static void rep_user_idle(id self, SEL cmd)
{
    static unsigned long n;
    /* Automatic lock only after the screen has come back once in this run. */
    if (disp_ok() && DISP_WORDS[3]) { wtime("IDLE_LOCK allowed"); orig_user_idle(self, cmd); return; }
    if (n++ < 10) wtime("IDLE_LOCK skipped");
}
typedef void (*void_bool_fn_t)(id, SEL, BOOL);
ORIG(autolaunch, void_bool_fn_t);
static void rep_autolaunch(id self, SEL cmd, BOOL boot)
{
    static unsigned long n;
    (void)self; (void)cmd; (void)boot;
    if (n++ == 0) wtime("AUTOLAUNCH skipped");
}
ORIG(bb_load, void_bool_fn_t);
static void rep_bb_load(id self, SEL cmd, BOOL migrate)
{
    (void)self; (void)cmd; (void)migrate;
    wtime("BB_PLUGINS skipped");
}

/* Home button.  SpringBoard receives every press (Runs 150 and 152) but never acts on it, for a reason
 * not found yet.  So after a release, wait HOME_WAIT_NS for a second press, then run iOS's own action for
 * one or two presses, unless iOS has answered by itself. */
#define HOME_WAIT_NS 500000000LL
static volatile unsigned long home_downs, home_ups, home_actions;
static volatile int home_force;
static unsigned long home_taps, home_actions_before;
static void (*p_after_f)(unsigned long long when, void *queue, void *ctx, void (*fn)(void *));
static unsigned long long (*p_time)(unsigned long long when, long long delta);
static void *p_main_q;
static void home_main(void *ctx);
typedef BOOL (*hid_event_fn_t)(id, SEL, void *);
typedef void (*menu_fn_t)(id, SEL, void *);
ORIG(hid_event, hid_event_fn_t);
ORIG(menu_down, menu_fn_t);
ORIG(menu_up, menu_fn_t);
ORIG(menu_action, void0_step_fn_t);
ORIG(gesture_running, bool_fn_t);
ORIG(menu_double, void0_step_fn_t);
ORIG(menu_held, void0_step_fn_t);
static int home_dark;                   /* the press that lights the screen needs no other answer */
static BOOL rep_hid_event(id self, SEL cmd, void *ev)
{
    static unsigned long n;
    BOOL r = orig_hid_event(self, cmd, ev);
    if (n++ < 40) { wtime("HID_EVENT"); wkv("HID_EVENT", "handled", r ? 1UL : 0UL); }
    return r;
}
static void rep_menu_down(id self, SEL cmd, void *ev)
{
    home_downs++;
    home_dark = disp_ok() && DISP_WORDS[1];
    if (!home_taps) home_actions_before = home_actions;
    wtime("HOME down");
    orig_menu_down(self, cmd, ev);
}
static void rep_menu_up(id self, SEL cmd, void *ev)
{
    home_ups++;
    wtime("HOME up");
    orig_menu_up(self, cmd, ev);
    home_taps++;
    if (p_after_f && p_time && p_main_q)
        p_after_f(p_time(0, HOME_WAIT_NS), p_main_q, (void *)home_ups, home_main);
}
static void rep_menu_action(id self, SEL cmd)
{
    home_actions++;
    wtime("HOME action");
    orig_menu_action(self, cmd);
}
/* A double press or a long press is an answer too: no fallback after these. */
static void rep_menu_double(id self, SEL cmd)
{
    home_actions++;
    wtime("HOME double press");
    orig_menu_double(self, cmd);
}
static void rep_menu_held(id self, SEL cmd)
{
    home_actions++;
    wtime("HOME held");
    orig_menu_held(self, cmd);
}
/* Control Center opens from the lock screen but not from the home screen: log every condition iOS checks. */
typedef BOOL (*cc_begin_fn_t)(id, SEL, id);
ORIG(cc_begin, cc_begin_fn_t);
ORIG(cc_show, void1_fn_t);
static BOOL rep_cc_begin(id self, SEL cmd, id g)
{
    id dm = m0((id)objc_getClass("SBSystemGestureManager"), "mainDisplayManager");
    id ic = m0((id)objc_getClass("SBIconController"), "sharedInstance");
    BOOL r = orig_cc_begin(self, cmd, g);
    wkv("CC begin", "result", (unsigned long)(r & 0xff));
    if (dm) wkv("CC", "general", (unsigned long)(((BOOL (*)(id, SEL, unsigned))objc_msgSend)(dm, S("isGestureWithTypeAllowed:"), 3) & 0xff));
    wkv("CC", "allows", (unsigned long)(mb0(self, "allowShowTransitionSystemGesture") & 0xff));
    wkv("CC", "transition", (unsigned long)(mb0(self, "allowShowTransition") & 0xff));
    wkv("CC", "moving", (unsigned long)(mb0(self, "isTransitioning") & 0xff));
    wkv("CC", "presented", (unsigned long)(mb0(self, "isPresented") & 0xff));
    wkv("CC", "grabber", (unsigned long)(mb0(self, "isGrabberVisible") & 0xff));
    if (responds(ic, "isScrolling")) wkv("CC", "icons scroll", (unsigned long)(mb0(ic, "isScrolling") & 0xff));
    if (responds(ic, "isFolderScrolling")) wkv("CC", "folder scrolls", (unsigned long)(mb0(ic, "isFolderScrolling") & 0xff));
    return r;
}
static void rep_cc_show(id self, SEL cmd, id g)
{
    wkv("CC gesture", "state", (unsigned long)((long (*)(id, SEL))objc_msgSend)(g, S("state")));
    orig_cc_show(self, cmd, g);
}
/* The touches of a swipe from the bottom edge reach iOS, but on the home screen its own recognizer never begins.
 * Watch the kernel's finger positions (commpage + 0xe00, struct tp_share: fingers from byte 64, six bytes each);
 * shortly after such a swipe, log what iOS thinks, and open Control Center if iOS has not. */
extern int usleep(unsigned int us);
static volatile int finger_recent;
static id cc_gesture;
typedef void (*add_gesture_fn_t)(id, SEL, id, unsigned);
ORIG(add_gesture, add_gesture_fn_t);
static void rep_add_gesture(id self, SEL cmd, id g, unsigned type)
{
    orig_add_gesture(self, cmd, g, type);
    if (type == 3) { cc_gesture = g; wkv("CC", "recognizer added, enabled", (unsigned long)(mb0(g, "isEnabled") & 0xff)); }
}
/* Run 239: the volume slider is missing in Control Center; write down what is there, twice */
static void cc_tree(void *ctx)
{
    static int done;
    id v = m0(m0((id)objc_getClass("SBControlCenterController"), "sharedInstance"), "view");
    const char *s;
    (void)ctx;
    if (!v || done >= 2 || !responds(v, "recursiveDescription")) return;
    s = (const char *)m0(m0(v, "recursiveDescription"), "UTF8String");
    if (!s) return;
    done++;
    wtime("CC tree");
    wstr(s); wstr("\n");
    wtime("CC tree end");
}
static void cc_swiped(void *ctx)
{
    id cc = m0((id)objc_getClass("SBControlCenterController"), "sharedInstance");
    id ic = m0((id)objc_getClass("SBIconController"), "sharedInstance");
    id dm = m0((id)objc_getClass("SBSystemGestureManager"), "mainDisplayManager");
    BOOL shown, may;
    (void)ctx;
    if (!cc || (disp_ok() && DISP_WORDS[1])) return;
    shown = mb0(cc, "isPresented") || mb0(cc, "isTransitioning");
    may = mb0(cc, "allowShowTransition");
    p_after_f(p_time(0, 1500000000LL), p_main_q, 0, cc_tree);
    wtime("CC swipe");
    wkv("CC swipe", "shown", (unsigned long)(shown & 0xff));
    wkv("CC swipe", "allowed", (unsigned long)(may & 0xff));
    wkv("CC swipe", "gesture allowed", (unsigned long)(mb0(cc, "allowShowTransitionSystemGesture") & 0xff));
    if (dm) wkv("CC swipe", "type 3", (unsigned long)(((BOOL (*)(id, SEL, unsigned))objc_msgSend)(dm, S("isGestureWithTypeAllowed:"), 3) & 0xff));
    if (responds(ic, "isFolderScrolling")) wkv("CC swipe", "folder scrolls", (unsigned long)(mb0(ic, "isFolderScrolling") & 0xff));
    if (cc_gesture) {
        wkv("CC swipe", "enabled", (unsigned long)(mb0(cc_gesture, "isEnabled") & 0xff));
        wkv("CC swipe", "state", (unsigned long)((long (*)(id, SEL))objc_msgSend)(cc_gesture, S("state")));
    }
    if (shown || !may) return;
    wtime("CC opened by the fallback");
    ((void (*)(id, SEL, BOOL))objc_msgSend)(cc, S("presentAnimated:"), 1);
}
static void *cc_watch(void *arg)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4e00u;
    const volatile unsigned short *f = (const volatile unsigned short *)0xffff4e40u;
    int was = 0, from_edge = 0, y = 0, x0 = 0, x = 0, held = 0;
    (void)arg;
    for (;;) {
        int down;
        usleep(was ? 15000 : 40000);
        if (w[0] != 0x4a335450u || (w[1] & 1)) continue;
        down = w[14] && (f[0] >> 8);
        if (down) {
            finger_recent = 25;
            x = f[1]; y = f[2];
            if (!was) { from_edge = y >= 1235; x0 = x; held = 0; }
            held++;
        } else if (was && from_edge && y < 1080 && x - x0 < 250 && x0 - x < 250 && held < 130 && p_after_f && p_time && p_main_q)
            p_after_f(p_time(0, 120000000LL), p_main_q, 0, cc_swiped);
        was = down;
    }
    return 0;
}
static BOOL rep_gesture_running(id self, SEL cmd)
{
    return home_force ? 0 : orig_gesture_running(self, cmd);
}
static void home_main(void *ctx)
{
    id app = m0((id)objc_getClass("UIApplication"), "sharedApplication");
    unsigned long taps = home_taps;
    if ((unsigned long)ctx != home_ups || home_downs > home_ups) return; /* another press is under way */
    home_taps = 0;
    if (home_dark) { wtime("HOME woke the screen"); return; }
    if (home_actions != home_actions_before) return; /* iOS answered: single, double or long press */
    wtime("HOME fallback");
    wkv("HOME fallback", "taps", taps);
    if (!app || !orig_menu_action || !orig_menu_double) return;
    /* the likeliest reasons for iOS to ignore a press */
    wkv("HOME fallback", "dim", ((BOOL (*)(id, SEL))objc_msgSend)(app, S("_isDim")) ? 1UL : 0UL);
    m0(app, "clearMenuButtonTimer");
    home_force = 1;
    m0(app, taps > 1 ? "handleMenuDoubleTap" : "_handleMenuButtonEvent");
    home_force = 0;
}
extern int usleep(unsigned int us);

/* Torch.  Control Center talks to AVFlashlight, which would ask Apple's camera driver.  Answer here and
 * pass the level to the kernel (selector 50 of the service in tools/xnushim_j3/mali.c; that one starts
 * about three minutes after the display). */
extern void *dlsym(void *handle, const char *name);
static float torch_level;
static unsigned torch_conn;
static int svc_call(unsigned sel, const unsigned long long *in, unsigned nin, unsigned long long *out, unsigned *nout)
{
    void *(*matching)(const char *) = (void *(*)(const char *))dlsym((void *)-2, "IOServiceMatching");
    unsigned (*find)(unsigned, void *) = (unsigned (*)(unsigned, void *))dlsym((void *)-2, "IOServiceGetMatchingService");
    int (*sopen)(unsigned, unsigned, unsigned, unsigned *) =
        (int (*)(unsigned, unsigned, unsigned, unsigned *))dlsym((void *)-2, "IOServiceOpen");
    int (*release)(unsigned) = (int (*)(unsigned))dlsym((void *)-2, "IOObjectRelease");
    int (*call)(unsigned, unsigned, const unsigned long long *, unsigned, unsigned long long *, unsigned *) =
        (int (*)(unsigned, unsigned, const unsigned long long *, unsigned, unsigned long long *, unsigned *))
        dlsym((void *)-2, "IOConnectCallScalarMethod");
    const unsigned *task = (const unsigned *)dlsym((void *)-2, "mach_task_self_");
    static volatile int opening;
    int kr = -1, i;
    if (!matching || !find || !sopen || !release || !call || !task) return -2;
    for (i = 0; !torch_conn && i < 100 && __sync_lock_test_and_set(&opening, 1); i++) usleep(10000);
    if (!torch_conn) {
        unsigned conn = 0, svc = find(0, matching("SGXDriver543"));
        if (svc) {
            kr = sopen(svc, *task, 0, &conn);
            release(svc);
        }
        if (!kr) torch_conn = conn;
    }
    __sync_lock_release(&opening);
    return torch_conn ? call(torch_conn, sel, in, nin, out, nout) : kr;
}
static int torch_send(unsigned step)
{
    unsigned long long in = step;
    int kr = svc_call(50, &in, 1, 0, 0);
    wkv("TORCH", "step", step);
    wkv("TORCH", "kr", (unsigned long)kr);
    return kr;
}
/* Run 221: which parts are switched on, and how often the cores wake (tools/xnushim_j3/smp.c, j3_power_read); then what the
 * cores do (emmc.c, cpu_look): looks, core 0 in programs, core 0 idle, core 1 in programs, core 1 idle. */
static void log_power(void)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4bc0u;
    unsigned long long v[16];
    unsigned n = 16, i;
    int kr = svc_call(52, 0, 0, v, &n);
    if (kr) { wkv("POWER", "kr", (unsigned long)kr); return; }
    wstr("[J3N] pwr0,1,2,slp,rst,asleep,eb0,eb1,rtc,mpll,ahb,apb,fiq0,fiq1,own1,ms|looks,u0,i0,u1,i1");
    for (i = 0; i < 16; i++) { wstr(" "); whex((unsigned)v[i]); }
    for (i = 1; i < 6; i++) { wstr(" "); whex(w[0] == 0x4a334355u ? w[i] : 0); }
    wraw("\n", 1);
}
/* Apple's init gives up without a camera, and its dealloc needs what init made: a small leak instead. */
static id rep_fl_init(id self, SEL cmd) { (void)cmd; return self; }
static BOOL rep_fl_yes(id self, SEL cmd) { (void)self; (void)cmd; return 1; }
static BOOL rep_fl_no(id self, SEL cmd) { (void)self; (void)cmd; return 0; }
static void rep_fl_nop(id self, SEL cmd) { (void)self; (void)cmd; }
static void fl_level(id self, float level)
{
    id key = m1((id)objc_getClass("NSString"), "stringWithUTF8String:", (id)"flashlightLevel");
    m1(self, "willChangeValueForKey:", key);
    torch_level = level;
    m1(self, "didChangeValueForKey:", key);
}
static BOOL rep_fl_set(id self, SEL cmd, float level, id *err)
{
    (void)cmd;
    if (err) *err = 0;
    if (!(level > 0)) level = 0;
    if (level > 1) level = 1;
    if (torch_send(level > 0 ? 1u + (unsigned)(level * 9.0f) : 0u)) return 0;
    fl_level(self, level);
    return 1;
}
static BOOL rep_fl_on(id self, SEL cmd, id *err) { (void)self; (void)cmd; if (err) *err = 0; return 1; }
static void rep_fl_off(id self, SEL cmd)
{
    (void)cmd;
    if (torch_level > 0 && !torch_send(0)) fl_level(self, 0);
}
static float rep_fl_level(id self, SEL cmd) { (void)self; (void)cmd; return torch_level; }

/* Run 137 CPU sampler (diagnostic only).  Every few seconds log the user-space stack of the
 * main thread and of each thread that is running, to find what keeps the CPU busy.  Kernel calls are looked up with
 * dlsym; nothing here allocates memory, because a suspended thread may hold the malloc lock. */
extern void *dlsym(void *handle, const char *name);
extern int open(const char *path, int flags, ...);
extern int close(int fd);
extern int dup2(int from, int to);
extern int usleep(unsigned int us);
extern unsigned int mach_task_self_;
#define SAMPLE_US 8000000u
#define SAMPLE_SYNC 4 /* flush the log every Nth sample; runs end in a forced power-off */
#define SAMPLE_FRAMES 40
static int (*p_task_threads)(unsigned, unsigned **, unsigned *);
static int (*p_thread_info)(unsigned, int, int *, unsigned *);
static int (*p_thread_get_state)(unsigned, int, unsigned *, unsigned *);
static int (*p_thread_suspend)(unsigned);
static int (*p_thread_resume)(unsigned);
static int (*p_vm_read_overwrite)(unsigned, unsigned, unsigned, unsigned, unsigned *);
static int (*p_vm_deallocate)(unsigned, unsigned, unsigned);
static int (*p_port_deallocate)(unsigned, unsigned);
static unsigned (*p_thread_self)(void);
static int (*p_fsync)(int);

/* Run 139, Setup.app only.  accountsd is disabled on this port, and Accounts.framework waits for
 * its reply on a semaphore with no time limit: in Run 138 Setup's main thread stayed in
 * -[ACAccountStore accountTypeWithAccountTypeIdentifier:] from 75 s after launch to the end.
 * ACDispatchCerberus is the framework's common wait and ignores its timeout argument, so give it
 * a real one.  The callers then return nil, which Setup handles as "no account". */
#define AC_WAIT_NS 2000000000LL
static int in_setup;
static long (*p_sem_wait)(void *sem, unsigned long long when);
static long (*p_sem_signal)(void *sem);
static unsigned long long (*p_dispatch_time)(unsigned long long when, long long delta);
static unsigned p_wait_trap;
typedef void (*ac_wait_fn_t)(id, SEL, id, unsigned int);
ORIG(ac_wait, ac_wait_fn_t);
static void rep_ac_wait(id self, SEL cmd, id sem, unsigned int timeout)
{
    static unsigned long n;
    (void)self; (void)cmd; (void)timeout;
    if (p_sem_wait(sem, p_dispatch_time(0, AC_WAIT_NS)) && n++ < 20) wtime("AC_WAIT timed out");
}

/* Safety net for the same kind of wait elsewhere: if the main thread is in the same endless
 * dispatch_semaphore_wait for STUCK_SAMPLES samples in a row, signal that semaphore once and
 * log it.  libdispatch keeps the semaphore in r6 and &sema->port in r5 across the kernel call;
 * check both, the port in r0 and the negative count before trusting it. */
#define STUCK_SAMPLES 4
static void unstick_main(const unsigned *st)
{
    static unsigned last_sem, last_sp, same;
    unsigned w[3] = { 0, 0, 0 }, got = 0, sem = st[6];
    if (!p_wait_trap || !p_sem_signal || st[15] != p_wait_trap + 8 || st[5] != sem + 0x20 ||
        p_vm_read_overwrite(mach_task_self_, sem + 0x20, 12, (unsigned)w, &got) || got != 12 ||
        w[0] != st[0] || (int)w[2] >= 0) {
        same = 0; last_sem = 0;
        return;
    }
    if (sem != last_sem || st[13] != last_sp) { last_sem = sem; last_sp = st[13]; same = 0; }
    if (++same < STUCK_SAMPLES) return;
    same = 0;
    wtime("SEM_STUCK signalled");
    p_sem_signal((void *)(unsigned long)sem);
}

static void sample_thread(unsigned th, unsigned idx)
{
    unsigned st[17], fr[SAMPLE_FRAMES], cnt = 17, n = 0, fp, i;
    int kr;
    if (p_thread_suspend(th)) return;
    kr = p_thread_get_state(th, 1 /* ARM_THREAD_STATE */, st, &cnt);
    if (!kr) {
        fp = st[7];
        while (n < SAMPLE_FRAMES && fp && !(fp & 3u)) {
            unsigned rec[2], got = 0;
            if (p_vm_read_overwrite(mach_task_self_, fp, 8, (unsigned)rec, &got) || got != 8) break;
            fr[n++] = rec[1];
            if (rec[0] <= fp) break;
            fp = rec[0];
        }
    }
    p_thread_resume(th);
    if (kr) return;
    wstr("[J3S] th="); wdec(idx);
    wstr(" pc="); whex(st[15]); wstr(" lr="); whex(st[14]); wstr(" fr");
    for (i = 0; i < n; i++) { wstr(" "); whex(fr[i]); }
    wraw("\n", 1);
    if (in_setup && idx == 0) unstick_main(st);
}

/* Run 141: log what the kernel's touch driver (tools/xnushim_j3/touch.c, struct tp_share) left in
 * the spare part of the commpage.  Words: 0 magic, 1 seq, 2 state, 3 err, 4-7 PMIC, 8 i2c ctl,
 * 9 chip id, 10 last message, 11 polls, 12 bad, 13 reports, 14 count, 15 CPU kHz; ring at byte 0x7c. */
static void log_touch(void)
{
    static unsigned seen, last_state = ~0u, last_err = ~0u, last_bad, calls;
    const volatile unsigned *w = (const volatile unsigned *)0xffff4e00u;
    const volatile unsigned *ring = w + 0x7c / 4;
    unsigned i, n;
    if (w[0] != 0x4a335450u) return;
    n = w[13];
    if (w[2] != last_state || w[3] != last_err || w[12] != last_bad || n != seen || calls++ % 15 == 0) {
        wstr("[J3T] state,err,pd0,vol0,pd1,vol1,ctl,chip,msg,polls,bad,reports,count,khz");
        for (i = 2; i < 16; i++) { wstr(" "); whex(w[i]); }
        wraw("\n", 1);
        last_state = w[2]; last_err = w[3]; last_bad = w[12];
    }
    if (n - seen > 16) seen = n - 16;
    for (; seen != n; seen++) {
        const volatile unsigned *r = ring + 4 * (seen % 16);
        wstr("[J3T] report ms,msg,finger,n");
        for (i = 0; i < 4; i++) { wstr(" "); whex(r[i]); }
        wraw("\n", 1);
    }
}

/* Second core: words from tools/xnushim_j3/smp.c, j3_smp_publish(). */
static void log_smp(void)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4fe0u;
    unsigned i;
    if (w[0] != 0x4a33534du) return;
    wstr("[J3C] ncpus,step,rst,pd,pwr,fiq0,fiq1");
    for (i = 1; i < 8; i++) { wstr(" "); whex(w[i]); }
    wraw("\n", 1);
}

/* Battery and charger: words from tools/xnushim_j3/battery.c, struct bat_share. */
static void log_battery(void)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4d00u;
    unsigned i;
    if (w[0] != 0x4a334254u || (w[1] & 1)) return;
    wstr("[J3B] err,polls,mv,ma,pct,rawv,rawi,ocv,soc,chgst,ctl0,ctl1,id,level");
    for (i = 2; i < 16; i++) { wstr(" "); whex(w[i]); }
    wraw("\n", 1);
}

/* Screen and torch: tools/xnushim_j3/disp.c and battery.c. */
static void log_screen(void)
{
    const volatile unsigned *t = (const volatile unsigned *)0xffff4d60u;
    unsigned i;
    if (disp_ok()) {
        wstr("[J3D] dark,offs,ons,requests,empty");
        for (i = 1; i < 6; i++) { wstr(" "); whex(DISP_WORDS[i]); }
        wraw("\n", 1);
    }
    if (t[0] == 0x4a33544cu) {
        wstr("[J3D] torch want,now,err,tries,regs");
        for (i = 1; i < 6; i++) { wstr(" "); whex(t[i]); }
        wraw("\n", 1);
    }
}

/* Timers and pictures: tools/xnushim_j3/disp.c, perf_publish. */
static void log_perf(void)
{
    const volatile unsigned *t = (const volatile unsigned *)0xffff4d80u;
    unsigned i;
    if (t[0] != 0x4a335046u) return;
    wstr("[J3F] set late core1:core0,overdue core1:core0,look1 ticks,n | flips,slow,unlatched,copies | binds,swaps | jobs,failed,err,raw,gp,pp,fault,init | pace: pictures,draw,show,ios | full,ticks,other,ticks | clk,sleeps | list late | look0 ticks,n");
    for (i = 1; i < 32; i++) { wstr(" "); whex(t[i]); }
    wraw("\n", 1);
}

/* Wi-Fi chip: words from tools/xnushim_j3/wifi.c. */
static void log_wifi(void)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4ce0u;
    unsigned i;
    if (w[0] != 0x4a335746u) return;
    wstr("[J3W] answers:err:step,version,supplies before:on,after:voltage,pins,clocks:reset,bytes:ms");
    for (i = 1; i < 8; i++) { wstr(" "); whex(w[i]); }
    wraw("\n", 1);
}

/* Graphics test: words from tools/xnushim_j3/gpu.c, struct gpu_share.  Absent in normal builds. */
static void log_gpu(void)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4f80u;
    unsigned i;
    if (w[0] != 0x4a334750u) return;
    wstr("[J3G] step,err,pwr,pmu,gp,pp0,pp1,l2,clk,raw,pixel");
    for (i = 1; i < 12; i++) { wstr(" "); whex(w[i]); }
    wraw("\n", 1);
}

/* Storage counters (tools/xnushim_j3/emmc.c, exy_emmc_publish) and iOS's own memory counters:
 * free, active, inactive, wired pages, then page-ins and page-outs since boot. */
static unsigned (*p_host_self)(void);
static int (*p_host_stats)(unsigned, int, unsigned *, unsigned *);
static void log_io(void)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4fb0u;
    unsigned v[16] = { 0 }, n = 15, i;
    if (w[3]) {
        wstr("[J3I] kib_read,kib_written,ms_busy,lines");
        for (i = 0; i < 4; i++) { wstr(" "); whex(w[i]); }
        wraw("\n", 1);
    }
    if (p_host_self && p_host_stats && !p_host_stats(p_host_self(), 2, v, &n)) {
        wstr("[J3M] free,active,inactive,wired,pageins,pageouts");
        for (i = 0; i < 4; i++) { wstr(" "); whex(v[i]); }
        wstr(" "); whex(v[6]); wstr(" "); whex(v[7]);
        wraw("\n", 1);
    }
}


/* While a finger is down and shortly after: what is SpringBoard's main thread doing? */
#define SWIPE_PROFILE 0     /* Run 164: the main thread is idle for about 90 % of a swipe */
static volatile int finger_recent;
static void *swipe_sampler(void *arg)
{
    unsigned left = 400;
    (void)arg;
    while (left) {
        unsigned *list = 0, count = 0, i;
        usleep(30000);
        if (finger_recent <= 0) continue;
        finger_recent--;
        if (p_task_threads(mach_task_self_, &list, &count)) continue;
        if (count) { wstr("[J3W] "); sample_thread(list[0], 0); left--; }
        for (i = 0; i < count; i++) p_port_deallocate(mach_task_self_, list[i]);
        p_vm_deallocate(mach_task_self_, (unsigned)list, count * sizeof(*list));
    }
    return 0;
}

/* iOS darkens a bright wallpaper under the clock and labels by drawing views into a picture; here the result is black
 * (Run 165: the stored picture and its small sample are right, the treated one is all 0xff000000).  Ask for the
 * untreated picture, which is a path of the same method. */
typedef void (*wp_setup_t)(id self, SEL cmd, id img, BOOL treated, BOOL plain);
static wp_setup_t orig_wp_setup;
static void rep_wp_setup(id self, SEL cmd, id img, BOOL treated, BOOL plain)
{
    wkv("WALLPAPER", "image", img ? 1UL : 0UL);
    wkv("WALLPAPER", "treated", (unsigned long)(unsigned char)treated);
    wkv("WALLPAPER", "plain", (unsigned long)(unsigned char)plain);
    orig_wp_setup(self, cmd, img, 0, 1);
}

/* The cores during a launch: tools/xnushim_j3/emmc.c, cpu_look.  Per line: ms, looks, core 0 in programs, core 0 idle,
 * core 1 in programs, core 1 idle since the line before, then the addresses the cores were at (core 0, core 1, ...). */
static void *launch_sampler(void *arg)
{
    const volatile unsigned *w = (const volatile unsigned *)0xffff4bc0u;
    extern unsigned long long mach_absolute_time(void);
    unsigned last[6] = { 0 }, i, was = 0;
    (void)arg;
    for (;;) {
        usleep(100000);
        if (!launch_look || w[0] != 0x4a334355u) { was = 0; continue; }
        launch_look--;
        if (was) {
            unsigned end = w[6], from = last[5];
            if (end - from > 44u) from = end - 44u;
            wstr("[J3L] "); wdec((unsigned long)((mach_absolute_time() * 1000ULL) >> 15));
            for (i = 0; i < 5; i++) { wstr(" "); wdec(w[1 + i] - last[i]); }
            wstr(" |");
            for (; from != end; from++) { wstr(" "); whex(w[8 + from % 48u]); }
            wraw("\n", 1);
        }
        for (i = 0; i < 6; i++) last[i] = w[1 + i];
        was = 1;
    }
    return 0;
}

static void *sampler_main(void *arg)
{
    unsigned self = p_thread_self(), ticks = 0;
    (void)arg;
    for (;;) {
        unsigned *list = 0, count = 0, i;
        usleep(SAMPLE_US);
        stop_reconnect_loops();
        if (p_task_threads(mach_task_self_, &list, &count)) continue;
        wtime("SAMPLE");
        { struct timeval tv = { 0, 0 }; gettimeofday(&tv, 0); wkv("CLOCK", "us", (unsigned long)tv.tv_usec); }
        if (launch_watch) { launch_watch--; if (ticks % 4) log_io(); }
        if (!in_setup) { log_touch(); if (ticks % 4 == 0) { log_smp(); log_io(); log_battery(); log_screen(); log_perf(); log_gpu(); log_wifi(); log_power(); } }
        for (i = 0; i < count; i++) {
            int info[10];
            unsigned ic = 10;
            /* THREAD_BASIC_INFO: info[6] is run_state, 1 = running.  Thread 0 is the main one. */
            if (list[i] != self && !p_thread_info(list[i], 3, info, &ic) && (i == 0 || info[6] == 1))
                sample_thread(list[i], i);
            p_port_deallocate(mach_task_self_, list[i]);
        }
        p_vm_deallocate(mach_task_self_, (unsigned)list, count * sizeof(*list));
        if (++ticks % SAMPLE_SYNC == 0 && p_fsync) p_fsync(2);
    }
    return 0;
}

static void start_sampler(void)
{
    void *dflt = (void *)-2; /* RTLD_DEFAULT */
    int (*p_pthread_create)(void **, const void *, void *(*)(void *), void *);
    unsigned long (*p_slide)(unsigned);
    void *t = 0;
#define SYM(var, name) *(void **)&var = dlsym(dflt, name)
    SYM(p_task_threads, "task_threads");
    SYM(p_thread_info, "thread_info");
    SYM(p_thread_get_state, "thread_get_state");
    SYM(p_thread_suspend, "thread_suspend");
    SYM(p_thread_resume, "thread_resume");
    SYM(p_vm_read_overwrite, "vm_read_overwrite");
    SYM(p_vm_deallocate, "vm_deallocate");
    SYM(p_port_deallocate, "mach_port_deallocate");
    SYM(p_thread_self, "mach_thread_self");
    SYM(p_fsync, "fsync");
    SYM(p_host_self, "mach_host_self");
    SYM(p_host_stats, "host_statistics");
    SYM(p_pthread_create, "pthread_create");
    SYM(p_slide, "_dyld_get_image_vmaddr_slide");
#undef SYM
    if (!p_task_threads || !p_thread_info || !p_thread_get_state || !p_thread_suspend ||
        !p_thread_resume || !p_vm_read_overwrite || !p_vm_deallocate || !p_port_deallocate ||
        !p_thread_self || !p_pthread_create || !p_slide) {
        wmsg("SAMPLER missing symbol");
        return;
    }
    /* For symbolication: main image slide, and one known shared cache address. */
    wstr("[J3S] slide="); whex(p_slide(0));
    wstr(" task_threads="); whex((unsigned long)p_task_threads); wraw("\n", 1);
    wkv("SAMPLER start", "err", (unsigned long)p_pthread_create(&t, 0, sampler_main, 0));
    *(void **)&p_after_f = dlsym(dflt, "dispatch_after_f");
    *(void **)&p_time = dlsym(dflt, "dispatch_time");
    p_main_q = dlsym(dflt, "_dispatch_main_q");
    av_after = (void (*)(unsigned long long, void *, void *, void (*)(void *)))p_after_f;
    av_main = p_main_q;
    if (objc_getClass("SBControlCenterController")) { if (av_after && av_main) p_pthread_create(&t, 0, av_watch, 0); p_pthread_create(&t, 0, cc_watch, 0); p_pthread_create(&t, 0, launch_sampler, 0); if (SWIPE_PROFILE) p_pthread_create(&t, 0, swipe_sampler, 0); }
}

/* iOS keeps blurred and tinted copies of the wallpaper.  Those on the phone are one plain colour: made before the wallpaper
 * worked (Run 167), and used again ever since.  Remove these copies once; iOS makes new ones. */
#define WPDIR "/var/mobile/Library/Caches/com.apple.springboard.sharedimagecache/Wallpaper/"
static void clear_old_wallpaper(void)
{
    extern int unlink(const char *);
    static const char *const names[] = {
        "shared-(-2:0:0:0.0:0:0.0:0.0)-untinted.cpbitmap",
        "shared-(2020:-1:0:1.8:30:0.0:0.0)-tinted.cpbitmap",
        "shared-(2020:0:0:0.0:0:0.0:0.0)-tinted.cpbitmap",
        "shared-(2020:0:0:0.0:0:0.0:0.0)-untinted.cpbitmap",
        "shared-(2020:0:0:1.0:60:0.0:0.0)-untinted.cpbitmap",
        "shared-(2020:0:0:1.8:30:0.0:0.0)-untinted.cpbitmap",
        "shared-(2020:1:0:0.0:0:0.0:0.0)-tinted.cpbitmap",
        "shared-(2030:0:0:0.0:0:0.0:0.0)-untinted.cpbitmap",
        "shared-(2070:0:0:0.0:0:0.0:0.0)-tinted.cpbitmap",
        "shared-(2070:0:0:0.0:0:0.0:0.0)-untinted.cpbitmap",
        "shared-(2071:0:0:0.0:0:0.0:0.0)-untinted.cpbitmap",
    };
    char path[256];
    unsigned i, k, n, done = 0;
    int fd = open(WPDIR "j3-cleared", 0x0a01 /* WRONLY|CREAT|EXCL */, 0644);
    if (fd < 0) return;
    close(fd);
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        for (n = 0; WPDIR[n]; n++) path[n] = WPDIR[n];
        for (k = 0; names[i][k] && n < sizeof(path) - 1; k++) path[n++] = names[i][k];
        path[n] = 0;
        if (!unlink(path)) done++;
    }
    wkv("WALLPAPER", "old copies removed", done);
}

/* iOS saved its answers about the device while the kernel had no model number yet, and uses them again until the file is gone.
 * Remove it once (Run 198); iOS writes a new one.  The marker lies beside it. */
#define MGFILE "/var/mobile/Library/Caches/com.apple.MobileGestalt.plist"
static void clear_old_answers(void)
{
    extern int unlink(const char *);
    int fd = open("/var/mobile/Library/Caches/j3-model-cleared", 0x0a01 /* WRONLY|CREAT|EXCL */, 0644);
    if (fd < 0) return;
    close(fd);
    wkv("GESTALT", "old answers removed", unlink(MGFILE) == 0);
}

/* The switcher's card of the home screen: when the animation ends, iOS on older chips (this one passes for an A5) hides the
 * live icons and shows a picture of the card, which has no icons here.  Keep the live view, as on newer chips.
 * Run 171 changed the switcher of iOS 8 (SBAppSwitcherController), which iOS 9 does not use. */
static signed char (*orig_home_snap)(id, SEL);
static signed char rep_home_snap(id self, SEL cmd) { (void)self; (void)cmd; return 0; }

__attribute__((constructor)) static void probe_init(void)
{
    if (!objc_getClass("SpringBoard")) {
        /* Setup.app: sampler, reconnect stop and wait limits only.  Its stderr is not captured, so use a file. */
        int fd = open("/var/mobile/Library/Logs/J3Setup.log", 0x0209 /* WRONLY|APPEND|CREAT */, 0644);
        if (fd >= 0) dup2(fd, 2);
        wtime("SETUP_PROBE constructor");
        in_setup = 1;
        stop_reconnect_loops();
        {
            void *dflt = (void *)-2; /* RTLD_DEFAULT */
            *(void **)&p_sem_wait = dlsym(dflt, "dispatch_semaphore_wait");
            *(void **)&p_sem_signal = dlsym(dflt, "dispatch_semaphore_signal");
            *(void **)&p_dispatch_time = dlsym(dflt, "dispatch_time");
            p_wait_trap = (unsigned)(unsigned long)dlsym(dflt, "semaphore_wait_trap");
            wkv("UNSTICK", "ready", p_wait_trap && p_sem_signal);
        }
        if (p_sem_wait && p_dispatch_time)
            install_class("ACDispatchCerberus", "waitOnSemaphore:withTimeout:", (IMP)rep_ac_wait, (IMP *)&orig_ac_wait);
        start_sampler();
        return;
    }
    wmsg("constructor");
    stop_reconnect_loops();
    start_sampler();
    install_class("SBFDeviceLockController", "_selectDeviceLockModel", (IMP)rep_select_model, (IMP *)&orig_select_model);
    clear_old_wallpaper();
    clear_old_answers();
    install_inst("MPAVRoutingController", "volumeControlIsAvailable", (IMP)rep_vol_there, (IMP *)&orig_vol_there);
    watch_sys_sounds();
    install_class("SBSoundPreferences", "playLockSound", (IMP)rep_lock_sound, (IMP *)&orig_lock_sound);
    install_inst("SBMediaController", "setRingerMuted:", (IMP)rep_ringer, (IMP *)&orig_ringer);
    install_inst("SBVoiceControlController", "handleHomeButtonHeld", (IMP)rep_voice, (IMP *)&orig_voice);
    install_inst("SBSoundController", "_playAVItem:forSound:", (IMP)rep_play_av, (IMP *)&orig_play_av);
    install_class("SBSwitcherMetahostingHomePageContentView", "_usesSnapshots", (IMP)rep_home_snap, (IMP *)&orig_home_snap);
    install_inst("SBFStaticWallpaperView", "_setupWallpaperImage:treated:forceNoTreatment:", (IMP)rep_wp_setup, (IMP *)&orig_wp_setup);
    install_inst("SBFDeviceLockController", "deviceLockModelRequestsDeviceWipe:", (IMP)rep_wipe_req, (IMP *)&orig_wipe_req);
    install_inst("SBFDeviceLockController", "_keybagLockStateChangedTo:", (IMP)rep_keybag_changed, (IMP *)&orig_keybag_changed);
    install_inst("SBDeviceLockController", "_wipeDevice", (IMP)rep_sb_wipe, (IMP *)&orig_sb_wipe);
    install_inst("SBDeviceLockController", "init", (IMP)rep_sb_init, (IMP *)&orig_sb_init);
    install_inst("SpringBoard", "wipeDeviceNow", (IMP)rep_wipe_now, (IMP *)&orig_wipe_now);
    install_inst("SBResetManager", "beginReset", (IMP)rep_begin_reset, (IMP *)&orig_begin_reset);
    install_inst("SBSyncController", "beginResetting:", (IMP)rep_begin_resetting, (IMP *)&orig_begin_resetting);
    install_inst("SBFDeviceLockModelJournaledDefaults", "_persistentStateQueue_loadLockState", (IMP)rep_jd_load, (IMP *)&orig_jd_load);
    install_inst("SBFDeviceLockModelJournaledDefaults", "_persistentStateQueue_evaluatePendingWipe", (IMP)rep_jd_eval, (IMP *)&orig_jd_eval);
    install_inst("SBFDeviceLockModelSEP", "_refreshStateForMkbState:notify:", (IMP)rep_sep_refresh, (IMP *)&orig_sep_refresh);
    install_inst("SBFDeviceLockModelEducationalMode", "_refreshStateForMkbState:notify:", (IMP)rep_edu_refresh, (IMP *)&orig_edu_refresh);
    install_inst("SBSetupManager", "updateInSetupMode", (IMP)rep_setup_update, (IMP *)&orig_setup_update);
#if J3_SKIP_SETUP
    install_inst("SBLockdownManager", "lockdownState", (IMP)rep_ld_state, (IMP *)&orig_ld_state);
    install_inst("SBLockdownManager", "brickedDevice", (IMP)rep_ld_bricked, (IMP *)&orig_ld_bricked);
#endif
    install_inst("SBSetupManager", "isInSetupMode", (IMP)rep_setup_is, (IMP *)&orig_setup_is);
    install_inst("SBSetupManager", "_setInSetupMode:", (IMP)rep_setup_set, (IMP *)&orig_setup_set);
    install_inst("SBApplicationController", "setupApplication", (IMP)rep_setup_app, (IMP *)&orig_setup_app);
    install_inst("SBLockScreenManager", "activationChanged:", (IMP)rep_activation_changed, (IMP *)&orig_activation_changed);
    install_inst("SBLockScreenManager", "_maybeLaunchBuddyForcingCheckIfNotBricked:", (IMP)rep_maybe_buddy, (IMP *)&orig_maybe_buddy);
    install_inst("SpringBoard", "applicationDidFinishLaunching:", (IMP)rep_app_did_finish, (IMP *)&orig_app_did_finish);
    install_inst("SpringBoard", "_performDeferredLaunchWork", (IMP)rep_perform_deferred, (IMP *)&orig_perform_deferred);
    install_inst("SpringBoard", "_transitionToBootDestination:", (IMP)rep_transition_boot, (IMP *)&orig_transition_boot);
    install_inst("SpringBoard", "launchApplicationWithIdentifier:suspended:", (IMP)rep_launch_app, (IMP *)&orig_launch_app);
    install_inst("SBLockScreenManager", "lockUIFromSource:withOptions:", (IMP)rep_lock_ui, (IMP *)&orig_lock_ui);
    install_inst("FBApplicationProcessWatchdogPolicy", "watchdogIntervalForProcess:eventContext:", (IMP)rep_wd_interval, (IMP *)&orig_wd_interval);
    install_inst("SBTelephonyManager", "_serverConnectionDidError:", (IMP)rep_ct_error, (IMP *)&orig_ct_error);
    install_inst("SBBacklightController", "_userEventsDidIdle", (IMP)rep_user_idle, (IMP *)&orig_user_idle);
    install_inst("SBApplication", "autoLaunchIfNecessaryOnBootOrInstall:", (IMP)rep_autolaunch, (IMP *)&orig_autolaunch);
    install_inst("BBLocalDataProviderStore", "loadAllDataProvidersAndPerformMigration:", (IMP)rep_bb_load, (IMP *)&orig_bb_load);
    install_inst("SpringBoard", "__handleHIDEvent:", (IMP)rep_hid_event, (IMP *)&orig_hid_event);
    install_inst("SpringBoard", "_menuButtonDown:", (IMP)rep_menu_down, (IMP *)&orig_menu_down);
    install_inst("SpringBoard", "_menuButtonUp:", (IMP)rep_menu_up, (IMP *)&orig_menu_up);
    install_inst("SpringBoard", "_handleMenuButtonEvent", (IMP)rep_menu_action, (IMP *)&orig_menu_action);
    install_inst("SpringBoard", "handleMenuDoubleTap", (IMP)rep_menu_double, (IMP *)&orig_menu_double);
    install_inst("SpringBoard", "_menuButtonWasHeld", (IMP)rep_menu_held, (IMP *)&orig_menu_held);
    {
        IMP old;
        install_class("AVFlashlight", "hasFlashlight", (IMP)rep_fl_yes, &old);
        install_inst("AVFlashlight", "init", (IMP)rep_fl_init, &old);
        install_inst("AVFlashlight", "dealloc", (IMP)rep_fl_nop, &old);
        install_inst("AVFlashlight", "isAvailable", (IMP)rep_fl_yes, &old);
        install_inst("AVFlashlight", "isOverheated", (IMP)rep_fl_no, &old);
        install_inst("AVFlashlight", "turnPowerOnWithError:", (IMP)rep_fl_on, &old);
        install_inst("AVFlashlight", "turnPowerOff", (IMP)rep_fl_off, &old);
        install_inst("AVFlashlight", "setFlashlightLevel:withError:", (IMP)rep_fl_set, &old);
        install_inst("AVFlashlight", "flashlightLevel", (IMP)rep_fl_level, &old);
    }
    install_inst("SBControlCenterController", "gestureRecognizerShouldBegin:", (IMP)rep_cc_begin, (IMP *)&orig_cc_begin);
    install_inst("SBControlCenterController", "_handleShowControlCenterGesture:", (IMP)rep_cc_show, (IMP *)&orig_cc_show);
    install_inst("SBSystemGestureManager", "addGestureRecognizer:withType:", (IMP)rep_add_gesture, (IMP *)&orig_add_gesture);
    install_inst("SBSystemGestureManager", "isAnyGestureRunning", (IMP)rep_gesture_running, (IMP *)&orig_gesture_running);
    install_inst("SBToAppsWorkspaceTransaction", "_beginTransition", (IMP)rep_tx_begin, (IMP *)&orig_tx_begin);
    install_inst("SBToAppsWorkspaceTransaction", "_synchronizeWithSceneUpdates", (IMP)rep_tx_sync, (IMP *)&orig_tx_sync);
    install_inst("SBToAppsWorkspaceTransaction", "_kickOffAnimation", (IMP)rep_tx_kick, (IMP *)&orig_tx_kick);
    install_inst("SBToAppsWorkspaceTransaction", "_beginAnimation", (IMP)rep_tx_anim, (IMP *)&orig_tx_anim);
    install_inst("SBToAppsWorkspaceTransaction", "_didComplete", (IMP)rep_tx_done, (IMP *)&orig_tx_done);
    install_inst("BKSDisplayRenderOverlay", "dismiss", (IMP)rep_ov_dismiss, (IMP *)&orig_ov_dismiss);
    install_inst("BKSDisplayRenderOverlay", "dismissWithAnimation:", (IMP)rep_ov_dismiss_anim, (IMP *)&orig_ov_dismiss_anim);
    install_inst("SBMainWorkspace", "watchdogFired:", (IMP)rep_ws_watchdog, (IMP *)&orig_ws_watchdog);
    install_inst("SBMainWorkspace", "requestTransitionWithOptions:builder:validator:", (IMP)rep_request, (IMP *)&orig_request);
    install_inst("SBApplication", "processWillLaunch:", (IMP)rep_will_launch, (IMP *)&orig_will_launch);
    install_inst("SBApplication", "processDidLaunch:", (IMP)rep_did_launch, (IMP *)&orig_did_launch);
    install_inst("SBApplication", "didActivateForScene:transactionID:", (IMP)rep_app_ready, (IMP *)&orig_app_ready);
    install_inst("SBMainWorkspace", "applicationProcessDidExit:withContext:", (IMP)rep_proc_exit, (IMP *)&orig_proc_exit);
    if (objc_getClass("ML3MusicLibrary")) {
        install_inst("ML3MusicLibrary", "connectionWillOpenDatabase:", (IMP)rep_ml3_willopen, (IMP *)&orig_ml3_willopen);
    } else {
        wmsg("ML3MusicLibrary no-class");
    }
    if (objc_getClass("ML3DatabaseConnection")) {
        install_inst("ML3DatabaseConnection", "open", (IMP)rep_ml3_open, (IMP *)&orig_ml3_open);
        install_inst("ML3DatabaseConnection", "_openWithFlags:", (IMP)rep_ml3_openflags, (IMP *)&orig_ml3_openflags);
        install_inst("ML3DatabaseConnection", "_handleConnectionErrorWhileOpening:", (IMP)rep_ml3_handleopen, (IMP *)&orig_ml3_handleopen);
        install_inst("ML3DatabaseConnection", "_databaseFilesAreWritable", (IMP)rep_ml3_writable, (IMP *)&orig_ml3_writable);
        install_inst("ML3DatabaseConnection", "_databaseFileExists", (IMP)rep_ml3_fileexists, (IMP *)&orig_ml3_fileexists);
    } else {
        wmsg("ML3DatabaseConnection no-class");
    }
    wmsg("constructor done");
}
