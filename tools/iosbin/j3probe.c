/* Temporary diagnostic dylib for Run 128: trace SpringBoard device-lock/wipe decisions. */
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
extern const char *ivar_getTypeEncoding(Ivar ivar);
extern id object_getIvar(id obj, Ivar ivar);
extern void objc_msgSend(void);
extern void *dlsym(void *handle, const char *symbol);
extern int open(const char *path, int flags, ...);
extern long write(int fd, const void *buf, unsigned long n);
extern int close(int fd);
extern int snprintf(char *buf, unsigned long size, const char *fmt, ...);

static int gfd = -1;
static char gbuf[1536];
static long g_sb_base = 0;

static void lg_open(void)
{
    if (gfd < 0)
        gfd = open("/var/mobile/Library/Logs/j3probe.log", 0x601, 0644);
}
static void lg_write(const char *p, unsigned long n)
{
    if (gfd < 0) lg_open();
    if (gfd >= 0) (void)write(gfd, p, n);
}
static void lg_str(const char *s)
{
    unsigned long n = 0;
    if (!s) s = "(null)";
    while (s[n]) n++;
    lg_write(s, n);
}
static void lg_begin(const char *tag)
{
    int n = snprintf(gbuf, sizeof(gbuf), "[probe] %s base=%08lx", tag, (unsigned long)g_sb_base);
    if (n > 0) lg_write(gbuf, (unsigned long)n < sizeof(gbuf) ? (unsigned long)n : sizeof(gbuf));
}
static void lg_end(void) { lg_write("\n", 1); }
static void lg_kvs(const char *k, const char *v)
{
    int n = snprintf(gbuf, sizeof(gbuf), " %s=%s", k, v ? v : "(null)");
    if (n > 0) lg_write(gbuf, (unsigned long)n < sizeof(gbuf) ? (unsigned long)n : sizeof(gbuf));
}
static void lg_kvu(const char *k, unsigned long v)
{
    int n = snprintf(gbuf, sizeof(gbuf), " %s=%lu", k, v);
    if (n > 0) lg_write(gbuf, (unsigned long)n < sizeof(gbuf) ? (unsigned long)n : sizeof(gbuf));
}
static void lg_kvh(const char *k, unsigned long v)
{
    int n = snprintf(gbuf, sizeof(gbuf), " %s=0x%lx", k, v);
    if (n > 0) lg_write(gbuf, (unsigned long)n < sizeof(gbuf) ? (unsigned long)n : sizeof(gbuf));
}

static SEL S(const char *name) { return sel_registerName(name); }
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
static const char *utf8(id o)
{
    id d;
    const char *p;
    if (!o) return "nil";
    d = m0(o, "description");
    if (!d) return "nil-desc";
    p = ((const char *(*)(id, SEL))objc_msgSend)(d, S("UTF8String"));
    return p ? p : "(no-utf8)";
}
static const char *cls_of(id o)
{
    if (!o) return "nil";
    return class_getName(object_getClass(o));
}

static void lg_stack(void)
{
    Class nt = objc_getClass("NSThread");
    id arr;
    unsigned long n, i;
    long base;
    int k;
    if (!nt) { lg_str(" stack=no-NSThread"); return; }
    arr = ((id (*)(id, SEL))objc_msgSend)((id)nt, S("callStackReturnAddresses"));
    if (!arr) { lg_str(" stack=nil"); return; }
    n = ((unsigned long (*)(id, SEL))objc_msgSend)(arr, S("count"));
    base = g_sb_base;
    k = snprintf(gbuf, sizeof(gbuf), " stack[%lu]:", n);
    if (k > 0) lg_write(gbuf, (unsigned long)k < sizeof(gbuf) ? (unsigned long)k : sizeof(gbuf));
    for (i = 0; i < n && i < 18; i++) {
        id num = ((id (*)(id, SEL, unsigned long))objc_msgSend)(arr, S("objectAtIndex:"), i);
        unsigned long a = ((unsigned long (*)(id, SEL))objc_msgSend)(num, S("unsignedLongValue"));
        long rel = (long)a - base;
        k = snprintf(gbuf, sizeof(gbuf), " %lx", a);
        if (k > 0) lg_write(gbuf, (unsigned long)k < sizeof(gbuf) ? (unsigned long)k : sizeof(gbuf));
        if (rel >= 0 && rel < 0x900000) {
            k = snprintf(gbuf, sizeof(gbuf), "(%lx)", (unsigned long)rel);
            if (k > 0) lg_write(gbuf, (unsigned long)k < sizeof(gbuf) ? (unsigned long)k : sizeof(gbuf));
        }
    }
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
static void lg_ivar(id obj, const char *name)
{
    Ivar iv;
    const char *ty;
    long off;
    if (!obj) { lg_kvs(name, "<nil-obj>"); return; }
    iv = find_ivar(object_getClass(obj), name);
    if (!iv) { lg_kvs(name, "<no-ivar>"); return; }
    ty = ivar_getTypeEncoding(iv);
    off = ivar_getOffset(iv);
    if (ty && ty[0] == '@') {
        id v = object_getIvar(obj, iv);
        lg_kvs(name, cls_of(v));
    } else if (ty && (ty[0] == 'c' || ty[0] == 'B' || ty[0] == 'C')) {
        unsigned char b = *(unsigned char *)((char *)obj + off);
        lg_kvu(name, (unsigned long)b);
    } else {
        unsigned int w = *(unsigned int *)((char *)obj + off);
        lg_kvh(name, (unsigned long)w);
    }
}
static void lg_dget(id dict, const char *key)
{
    Class ns = objc_getClass("NSString");
    id ks, v;
    if (!dict || !ns) { lg_kvs(key, "<no-dict>"); return; }
    ks = ((id (*)(id, SEL, const char *))objc_msgSend)((id)ns, S("stringWithUTF8String:"), key);
    v = m1(dict, "objectForKey:", ks);
    lg_kvs(key, utf8(v));
}

static void lg_model_state(const char *where, id model)
{
    lg_begin(where);
    lg_kvs("model", cls_of(model));
    if (model) {
        lg_ivar(model, "_pendingWipe");
        lg_ivar(model, "_permanentlyBlocked");
        lg_ivar(model, "_unblockTime");
        lg_ivar(model, "_securityDefaults");
    }
    lg_end();
}

static void lg_security_defaults(const char *where)
{
    static const char *gets[] = {
        "isPendingDeviceWipe", "pendingDeviceWipe",
        "isDeviceWipeEnabled", "deviceWipeEnabled",
        "isBlockedForPasscode", "blockedForPasscode",
        "numberOfFailedPasscodeAttempts",
        "isBlockedForThermal", "dontLockEver",
        "allowLockAndUnlockWithCase"
    };
    Class cls = objc_getClass("SBSecurityDefaults");
    id obj, store;
    unsigned long i;
    lg_begin(where);
    if (!cls) { lg_str(" missing-SBSecurityDefaults"); lg_end(); return; }
    obj = m0(m0((id)cls, "alloc"), "init");
    if (!obj) { lg_str(" init-failed"); lg_end(); return; }
    for (i = 0; i < sizeof(gets) / sizeof(gets[0]); i++) {
        if (responds(obj, gets[i])) {
            id v = m0(obj, gets[i]);
            lg_kvs(gets[i], utf8(v));
            if (v && responds(v, "boolValue"))
                lg_kvu("bool", (unsigned long)(mb0(v, "boolValue") ? 1 : 0));
        } else {
            lg_kvs(gets[i], "<no-sel>");
        }
    }
    store = responds(obj, "_store") ? m0(obj, "_store") : 0;
    if (store && responds(store, "dictionaryRepresentation")) {
        id d = m0(store, "dictionaryRepresentation");
        lg_kvs("store", utf8(d));
    }
    lg_end();
}

static void *g_mg_bool;
static void lg_hassep(void)
{
    Class ns = objc_getClass("NSString");
    id s;
    int ans;
    if (!g_mg_bool) g_mg_bool = dlsym((void *)-2, "MGGetBoolAnswer");
    lg_begin("HasSEP");
    if (!g_mg_bool) { lg_str(" no-MGGetBoolAnswer"); lg_end(); return; }
    if (!ns) { lg_str(" no-NSString"); lg_end(); return; }
    s = ((id (*)(id, SEL, const char *))objc_msgSend)((id)ns, S("stringWithUTF8String:"), "HasSEP");
    ans = ((int (*)(id))g_mg_bool)(s);
    lg_kvu("ans", (unsigned long)(unsigned int)ans);
    lg_end();
}

static void lg_controller(const char *where, id ctrl)
{
    id model = 0;
    Ivar iv;
    lg_begin(where);
    lg_kvs("ctrl", cls_of(ctrl));
    iv = ctrl ? find_ivar(object_getClass(ctrl), "_lockoutModel") : 0;
    if (iv) model = object_getIvar(ctrl, iv);
    lg_kvs("model", cls_of(model));
    if (model) {
        lg_ivar(model, "_pendingWipe");
        lg_ivar(model, "_permanentlyBlocked");
        lg_ivar(model, "_securityDefaults");
    }
    lg_stack();
    lg_end();
}

#define ORIG(name, type) static type orig_##name
typedef id (*sel_fn_t)(id, SEL);
typedef void (*void_fn_t)(id, SEL);
typedef void (*void1_fn_t)(id, SEL, id);
typedef void (*voidu_fn_t)(id, SEL, unsigned int);
typedef id (*init_fn_t)(id, SEL);

ORIG(select_model, sel_fn_t);
static id rep_select_model(id self, SEL cmd)
{
    id result;
    lg_begin("selectModel");
    lg_kvs("selfClass", class_getName((Class)self));
    lg_end();
    lg_hassep();
    result = orig_select_model(self, cmd);
    lg_begin("selectModelResult");
    lg_kvs("model", cls_of(result));
    lg_end();
    return result;
}

ORIG(wipe_req, void1_fn_t);
static void rep_wipe_req(id self, SEL cmd, id model)
{
    lg_controller("deviceLockModelRequestsDeviceWipe", self);
    lg_kvs("argModel", cls_of(model));
    if (model) {
        lg_ivar(model, "_pendingWipe");
        lg_ivar(model, "_permanentlyBlocked");
    }
    lg_security_defaults("securityDefaults_at_wipe_request");
    orig_wipe_req(self, cmd, model);
}

ORIG(sb_wipe, void_fn_t);
static void rep_sb_wipe(id self, SEL cmd)
{
    lg_controller("SBDeviceLockController._wipeDevice", self);
    lg_security_defaults("securityDefaults_at_sb_wipe");
    orig_sb_wipe(self, cmd);
}

ORIG(sb_init, init_fn_t);
static id rep_sb_init(id self, SEL cmd)
{
    id r = orig_sb_init(self, cmd);
    lg_controller("SBDeviceLockController.init", self);
    return r;
}

ORIG(wipe_now, void_fn_t);
static void rep_wipe_now(id self, SEL cmd)
{
    lg_begin("SpringBoard.wipeDeviceNow");
    lg_stack();
    lg_end();
    orig_wipe_now(self, cmd);
}

ORIG(begin_reset, void_fn_t);
static void rep_begin_reset(id self, SEL cmd)
{
    lg_begin("SBResetManager.beginReset");
    lg_stack();
    lg_end();
    orig_begin_reset(self, cmd);
}

ORIG(begin_resetting, voidu_fn_t);
static void rep_begin_resetting(id self, SEL cmd, unsigned int arg)
{
    lg_begin("SBSyncController.beginResetting");
    lg_kvu("arg", arg);
    lg_stack();
    lg_end();
    orig_begin_resetting(self, cmd, arg);
}

ORIG(keybag_changed, voidu_fn_t);
static void rep_keybag_changed(id self, SEL cmd, unsigned int state)
{
    lg_begin("keybagLockStateChangedTo");
    lg_kvs("ctrl", cls_of(self));
    lg_kvu("state", state);
    lg_end();
    orig_keybag_changed(self, cmd, state);
}

ORIG(jd_load, void_fn_t);
static void rep_jd_load(id self, SEL cmd)
{
    lg_model_state("jd_loadLockState_before", self);
    lg_security_defaults("securityDefaults_at_jd_load_before");
    orig_jd_load(self, cmd);
    lg_model_state("jd_loadLockState_after", self);
}

ORIG(jd_eval, void_fn_t);
static void rep_jd_eval(id self, SEL cmd)
{
    lg_model_state("jd_evalPendingWipe_enter", self);
    orig_jd_eval(self, cmd);
    lg_model_state("jd_evalPendingWipe_exit", self);
}

typedef void (*refresh_fn_t)(id, SEL, id, unsigned int);
ORIG(sep_refresh, refresh_fn_t);
static void rep_sep_refresh(id self, SEL cmd, id state, unsigned int notify)
{
    lg_model_state("sep_refreshState_enter", self);
    lg_begin("sep_state_dict");
    lg_kvs("dict", utf8(state));
    lg_dget(state, "fa");
    lg_dget(state, "sw");
    lg_dget(state, "boff");
    lg_dget(state, "ls");
    lg_end();
    orig_sep_refresh(self, cmd, state, notify);
    lg_model_state("sep_refreshState_after", self);
}

ORIG(edu_refresh, refresh_fn_t);
static void rep_edu_refresh(id self, SEL cmd, id state, unsigned int notify)
{
    lg_model_state("edu_refreshState_enter", self);
    lg_begin("edu_state_dict");
    lg_kvs("dict", utf8(state));
    lg_dget(state, "fa");
    lg_dget(state, "sw");
    lg_dget(state, "boff");
    lg_dget(state, "ls");
    lg_end();
    orig_edu_refresh(self, cmd, state, notify);
    lg_model_state("edu_refreshState_after", self);
}

static void install_inst(const char *clsname, const char *selname, IMP repl, IMP *orig)
{
    Class cls = objc_getClass(clsname);
    Method m;
    lg_begin("hook");
    lg_kvs("class", clsname);
    lg_kvs("sel", selname);
    if (!cls) { lg_kvs("result", "no-class"); lg_end(); return; }
    m = class_getInstanceMethod(cls, S(selname));
    if (!m) { lg_kvs("result", "no-method"); lg_end(); return; }
    *orig = method_getImplementation(m);
    method_setImplementation(m, repl);
    lg_kvs("result", "ok");
    lg_end();
}

static void install_class(const char *clsname, const char *selname, IMP repl, IMP *orig)
{
    Class cls = objc_getClass(clsname);
    Method m;
    lg_begin("hook_cls");
    lg_kvs("class", clsname);
    lg_kvs("sel", selname);
    if (!cls) { lg_kvs("result", "no-class"); lg_end(); return; }
    m = class_getClassMethod(cls, S(selname));
    if (!m) { lg_kvs("result", "no-method"); lg_end(); return; }
    *orig = method_getImplementation(m);
    method_setImplementation(m, repl);
    lg_kvs("result", "ok");
    lg_end();
}

__attribute__((constructor)) static void probe_init(void)
{
    lg_open();
    lg_begin("constructor");
    lg_end();
    install_class("SBFDeviceLockController", "_selectDeviceLockModel", (IMP)rep_select_model, (IMP *)&orig_select_model);
    install_inst("SBFDeviceLockController", "deviceLockModelRequestsDeviceWipe:", (IMP)rep_wipe_req, (IMP *)&orig_wipe_req);
    install_inst("SBFDeviceLockController", "_keybagLockStateChangedTo:", (IMP)rep_keybag_changed, (IMP *)&orig_keybag_changed);
    install_inst("SBDeviceLockController", "_wipeDevice", (IMP)rep_sb_wipe, (IMP *)&orig_sb_wipe);
    if (orig_sb_wipe) g_sb_base = (long)orig_sb_wipe - 0x2d76c5;
    lg_begin("sb_base");
    lg_kvh("orig_sb_wipe", (unsigned long)(void *)orig_sb_wipe);
    lg_end();
    install_inst("SBDeviceLockController", "init", (IMP)rep_sb_init, (IMP *)&orig_sb_init);
    install_inst("SpringBoard", "wipeDeviceNow", (IMP)rep_wipe_now, (IMP *)&orig_wipe_now);
    install_inst("SBResetManager", "beginReset", (IMP)rep_begin_reset, (IMP *)&orig_begin_reset);
    install_inst("SBSyncController", "beginResetting:", (IMP)rep_begin_resetting, (IMP *)&orig_begin_resetting);
    install_inst("SBFDeviceLockModelJournaledDefaults", "_persistentStateQueue_loadLockState", (IMP)rep_jd_load, (IMP *)&orig_jd_load);
    install_inst("SBFDeviceLockModelJournaledDefaults", "_persistentStateQueue_evaluatePendingWipe", (IMP)rep_jd_eval, (IMP *)&orig_jd_eval);
    install_inst("SBFDeviceLockModelSEP", "_refreshStateForMkbState:notify:", (IMP)rep_sep_refresh, (IMP *)&orig_sep_refresh);
    install_inst("SBFDeviceLockModelEducationalMode", "_refreshStateForMkbState:notify:", (IMP)rep_edu_refresh, (IMP *)&orig_edu_refresh);
    lg_begin("constructor_done");
    lg_end();
}
