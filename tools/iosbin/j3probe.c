/* Temporary Run 131 diagnostic dylib: trace SpringBoard device-lock/wipe decisions.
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
static BOOL rep_setup_update(id self, SEL cmd)
{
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

ORIG(transition_boot, void_ptr_fn_t);
static void rep_transition_boot(id self, SEL cmd, unsigned char *arg)
{
    wkv("TRANSITION_BOOT enter", "arg", arg ? (unsigned long)*arg : 0x100UL);
    orig_transition_boot(self, cmd, arg);
    wkv("TRANSITION_BOOT exit", "arg", arg ? (unsigned long)*arg : 0x100UL);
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

__attribute__((constructor)) static void probe_init(void)
{
    wmsg("constructor");
    install_class("SBFDeviceLockController", "_selectDeviceLockModel", (IMP)rep_select_model, (IMP *)&orig_select_model);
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
    install_inst("SBSetupManager", "isInSetupMode", (IMP)rep_setup_is, (IMP *)&orig_setup_is);
    install_inst("SBSetupManager", "_setInSetupMode:", (IMP)rep_setup_set, (IMP *)&orig_setup_set);
    install_inst("SBApplicationController", "setupApplication", (IMP)rep_setup_app, (IMP *)&orig_setup_app);
    install_inst("SBLockScreenManager", "activationChanged:", (IMP)rep_activation_changed, (IMP *)&orig_activation_changed);
    install_inst("SBLockScreenManager", "_maybeLaunchBuddyForcingCheckIfNotBricked:", (IMP)rep_maybe_buddy, (IMP *)&orig_maybe_buddy);
    install_inst("SpringBoard", "applicationDidFinishLaunching:", (IMP)rep_app_did_finish, (IMP *)&orig_app_did_finish);
    install_inst("SpringBoard", "_performDeferredLaunchWork", (IMP)rep_perform_deferred, (IMP *)&orig_perform_deferred);
    install_inst("SpringBoard", "_transitionToBootDestination:", (IMP)rep_transition_boot, (IMP *)&orig_transition_boot);
    install_inst("SpringBoard", "launchApplicationWithIdentifier:suspended:", (IMP)rep_launch_app, (IMP *)&orig_launch_app);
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
