/*
 * j3touchd: passes touches from our kernel (tools/xnushim_j3/touch.c) to backboardd.
 *
 * The kernel leaves the current fingers in a spare part of the commpage.  This daemon turns
 * changes into digitizer events.  The event layout, the virtual HID device and the sender ID
 * lookup are adapted from touchd.c in square3ang/m0xnu (GPL-3.0), which does this on the same
 * iOS 9.3.5 kernel.
 */
#include <stdint.h>
#include <stddef.h>

#define TP_MAX    10u
#define TP_MAGIC  0x4a335450u
#define SCREEN_W  720.0f
#define SCREEN_H  1280.0f

struct finger { uint8_t id, down; uint16_t x, y; };           /* as struct j3_touch */
struct share_head { uint32_t w[16]; struct finger t[TP_MAX]; }; /* start of struct tp_share */
struct rep { uint32_t ms, msg, f0, n; };                        /* one changed report */
#define RING 16u
struct share { struct share_head h; struct rep ring[RING]; };
_Static_assert(offsetof(struct share, ring) == 0x7c, "same layout as the kernel");
enum { W_MAGIC = 0, W_SEQ = 1, W_STATE = 2, W_REPORTS = 13, W_COUNT = 14 };

/* Event mask bits */
#define EV_RANGE    1u
#define EV_TOUCH    2u
#define EV_POSITION 4u
#define EV_IDENTITY 32u

/* Put the reported fingers into slots by ID.  A finger that is missing or lifted counts as up
 * and keeps its last position, so a release happens where the finger was. */
void slots_update(struct finger *slot, const struct finger *t, uint32_t count)
{
    uint32_t i;
    for (i = 0; i < TP_MAX; i++)
        slot[i].down = 0;
    for (i = 0; i < count && i < TP_MAX; i++) {
        if (t[i].id == 0 || t[i].id > TP_MAX)
            continue;
        slot[t[i].id - 1u] = t[i];
    }
}

/* iOS can keep the CPU busy for longer than a whole slide.  Reading only the current state then
 * loses most of it (Run 143: slides to x = 700 arrived as short ones), so missed reports are
 * replayed from the kernel's ring.  To give a slow system little to do, only the first and last
 * report of each stretch with the same finger count is sent. */
int replay_send(const struct rep *r, uint32_t count, uint32_t i)
{
    return i == 0 || i + 1u >= count || r[i - 1u].n != r[i].n || r[i + 1u].n != r[i].n;
}

/* The ring keeps the first finger only.  Returns the finger count, or -1 if the report does not
 * describe all fingers (several, or not decodable). */
int replay_fingers(const struct rep *r, struct finger *t)
{
    if (r->n > 1u)
        return -1;
    if (r->n == 1u) {
        t->id = (uint8_t)(r->f0 >> 28);
        t->x = (uint16_t)((r->f0 >> 12) & 0xfffu);
        t->y = (uint16_t)(r->f0 & 0xfffu);
        t->down = (uint8_t)(t->id && ((r->msg >> (t->id - 1u)) & 1u));
    }
    return (int)r->n;
}

/* Kernel milliseconds to 32.768 kHz ticks without 64-bit division. */
uint32_t ms_ticks(uint32_t ms) { return ms / 125u * 4096u + ms % 125u * 4096u / 125u; }

/* What changed for one finger; 0 = nothing to send. */
uint32_t finger_mask(const struct finger *prev, const struct finger *cur)
{
    if (cur->down != prev->down)
        return EV_RANGE | EV_TOUCH | (cur->down ? EV_POSITION | EV_IDENTITY : 0u);
    if (cur->down && (cur->x != prev->x || cur->y != prev->y))
        return EV_POSITION;
    return 0;
}

/* Buttons from tools/xnushim_j3/buttons.c: home, power, volume up, volume down. */
static const uint16_t button_usage[4] = { 0x40, 0x30, 0xe9, 0xea }; /* consumer page */
/* Power is sent only once the kernel has agreed never to put the whole phone to sleep, because this
 * port cannot resume from that.  Screen off is fine (tools/xnushim_j3/disp.c). */
static uint32_t buttons_sent = 0xdu;

#ifndef J3_HOST_TEST
typedef const void *CFTypeRef;
extern uint32_t kIOMasterPortDefault;
extern void *IOServiceMatching(const char *);
extern uint32_t IOServiceGetMatchingService(uint32_t, void *);
extern int IOObjectRelease(uint32_t);
extern int IORegistryEntrySetCFProperty(uint32_t, CFTypeRef, CFTypeRef);
extern int IORegistryEntryGetRegistryEntryID(uint32_t, uint64_t *);
extern void *IOHIDUserDeviceCreate(CFTypeRef, CFTypeRef);
extern void *IOHIDEventSystemClientCreateWithType(CFTypeRef, int, CFTypeRef);
extern void IOHIDEventSystemClientDispatchEvent(void *, CFTypeRef);
extern CFTypeRef IOHIDEventSystemClientCopyServices(void *);
extern CFTypeRef IOHIDServiceClientGetRegistryID(CFTypeRef);
extern CFTypeRef IOHIDEventCreateDigitizerEvent(CFTypeRef, uint64_t, uint32_t, uint32_t, uint32_t,
    uint32_t, uint32_t, float, float, float, float, float, uint32_t, uint32_t, uint32_t);
extern CFTypeRef IOHIDEventCreateDigitizerFingerEvent(CFTypeRef, uint64_t, uint32_t, uint32_t,
    uint32_t, float, float, float, float, float, uint32_t, uint32_t, uint32_t);
extern CFTypeRef IOHIDEventCreateKeyboardEvent(CFTypeRef, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t);
extern void IOHIDEventAppendEvent(CFTypeRef, CFTypeRef, uint32_t);
extern void IOHIDEventSetIntegerValue(CFTypeRef, uint32_t, long);
extern void IOHIDEventSetSenderID(CFTypeRef, uint64_t);
extern const CFTypeRef kCFBooleanTrue;
extern const void *kCFTypeDictionaryKeyCallBacks, *kCFTypeDictionaryValueCallBacks;
extern void *CFDictionaryCreateMutable(CFTypeRef, long, const void *, const void *);
extern void CFDictionarySetValue(void *, const void *, const void *);
extern CFTypeRef CFDataCreate(CFTypeRef, const uint8_t *, long);
extern CFTypeRef CFStringCreateWithCString(CFTypeRef, const char *, uint32_t);
extern CFTypeRef CFNumberCreate(CFTypeRef, long, const void *);
extern unsigned char CFNumberGetValue(CFTypeRef, long, void *);
extern long CFArrayGetCount(CFTypeRef);
extern const void *CFArrayGetValueAtIndex(CFTypeRef, long);
extern void CFRelease(CFTypeRef);
extern uint64_t mach_absolute_time(void);
extern long write(int, const void *, size_t);
extern int usleep(unsigned);
extern void sync(void);
extern int setpriority(int, unsigned, int);
extern uint32_t mach_thread_self(void);
extern int thread_policy_set(uint32_t, uint32_t, const uint32_t *, uint32_t);
extern int snprintf(char *, size_t, const char *, ...);
extern size_t strlen(const char *);

#define FIELD_COLLECTION 0x000b0016u
#define FIELD_CHILD_MASK 0x000b0018u
#define FIELD_INTEGRATED 0x000b0019u
#define TRANSDUCER_HAND  3u

/* backboardd looks for a built-in digitizer, usage page 0x0d, usage 0x0c.  No reports are sent
 * through this device; it exists so that events have a sender backboardd knows. */
static const uint8_t hid_desc[] = {
    0x05, 0x0d, 0x09, 0x04, 0xa1, 0x01, 0x85, 0x01,
    0x05, 0x0d, 0x09, 0x22, 0xa1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7f, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x15, 0x00, 0x26, 0xcf, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x26, 0xff, 0x04, 0x81, 0x02,
    0xc0, 0xc0,
    0x05, 0x0d, 0x09, 0x0c, 0xa1, 0x01, 0x85, 0x03,
    0x06, 0x00, 0xff, 0x09, 0x01, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0xc0
};

static uint64_t sender = 0x8000000817319372ull; /* until the real one is known */
static int sender_known;

#define LOG(...) do { char b_[200]; snprintf(b_, sizeof b_, "[J3TOUCHD] " __VA_ARGS__); \
                      write(2, b_, strlen(b_)); } while (0)

static void put(void *d, const char *key, CFTypeRef v, int release)
{
    CFTypeRef k = CFStringCreateWithCString(0, key, 0x08000100u);
    CFDictionarySetValue(d, k, v);
    CFRelease(k);
    if (release)
        CFRelease(v);
}
static void put_int(void *d, const char *key, int32_t v)
{
    put(d, key, CFNumberCreate(0, 3, &v), 1);
}

static void *make_device(void)
{
    void *dev, *d = CFDictionaryCreateMutable(0, 0, &kCFTypeDictionaryKeyCallBacks,
                                              &kCFTypeDictionaryValueCallBacks);
    put(d, "ReportDescriptor", CFDataCreate(0, hid_desc, sizeof hid_desc), 1);
    put(d, "Product", CFStringCreateWithCString(0, "J3 MultiTouch", 0x08000100u), 1);
    put(d, "Transport", CFStringCreateWithCString(0, "I2C", 0x08000100u), 1);
    put_int(d, "VendorID", 0x05ac);
    put_int(d, "ProductID", 0x0201);
    put_int(d, "PrimaryUsagePage", 0x0d);
    put_int(d, "PrimaryUsage", 0x04);
    put(d, "Built-In", kCFBooleanTrue, 0);
    put(d, "DisplayIntegrated", kCFBooleanTrue, 0);
    dev = IOHIDUserDeviceCreate(0, d);
    CFRelease(d);
    return dev;
}

static void find_sender(void *client)
{
    uint64_t id = 0;
    long n = 0;
    uint32_t svc;
    CFTypeRef a = IOHIDEventSystemClientCopyServices(client);
    if (a) {
        n = CFArrayGetCount(a);
        if (n > 0) {
            CFTypeRef num = IOHIDServiceClientGetRegistryID(CFArrayGetValueAtIndex(a, 0));
            if (num)
                CFNumberGetValue(num, 4, &id);
        }
        CFRelease(a);
    }
    if (!id && (svc = IOServiceGetMatchingService(kIOMasterPortDefault, IOServiceMatching("IOHIDEventDriver")))) {
        IORegistryEntryGetRegistryEntryID(svc, &id);
        IOObjectRelease(svc);
    }
    if (id) {
        sender = id;
        sender_known = 1;
    }
    LOG("services=%ld sender=0x%llx known=%d\n", n, (unsigned long long)sender, sender_known);
}

static void send_touch(void *client, const struct finger *prev, const struct finger *cur, uint64_t ts)
{
    uint32_t i, mask = 0, m, any = 0;
    const struct finger *lead = 0;
    CFTypeRef hand;
    for (i = 0; i < TP_MAX; i++) {
        mask |= finger_mask(&prev[i], &cur[i]);
        if (cur[i].down) {
            if (!any)
                lead = &cur[i];
            any = 1;
        } else if (prev[i].down && !lead) {
            lead = &cur[i];
        }
    }
    if (!mask || !lead)
        return;
    hand = IOHIDEventCreateDigitizerEvent(0, ts, TRANSDUCER_HAND, 0, 0, mask, 0,
        lead->x / SCREEN_W, lead->y / SCREEN_H, 0, 0, 0, any, any, 0);
    if (!hand)
        return;
    IOHIDEventSetIntegerValue(hand, FIELD_COLLECTION, 1);
    IOHIDEventSetIntegerValue(hand, FIELD_CHILD_MASK, (long)mask);
    IOHIDEventSetIntegerValue(hand, FIELD_INTEGRATED, 1);
    IOHIDEventSetSenderID(hand, sender);
    for (i = 0; i < TP_MAX; i++) {
        CFTypeRef f;
        if (!cur[i].down && !prev[i].down)
            continue;
        m = finger_mask(&prev[i], &cur[i]);
        f = IOHIDEventCreateDigitizerFingerEvent(0, ts, i + 1u, i + 1u, m ? m : EV_POSITION,
            cur[i].x / SCREEN_W, cur[i].y / SCREEN_H, 0, cur[i].down ? 1.0f : 0.0f, 0,
            cur[i].down, cur[i].down, 0);
        if (!f)
            continue;
        IOHIDEventSetIntegerValue(f, FIELD_INTEGRATED, 1);
        IOHIDEventSetSenderID(f, sender);
        IOHIDEventAppendEvent(hand, f, 0);
        CFRelease(f);
    }
    IOHIDEventSystemClientDispatchEvent(client, hand);
    CFRelease(hand);
}

static void send_buttons(void *client, uint32_t prev, uint32_t cur)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        uint32_t down = (cur >> i) & 1u;
        CFTypeRef e;
        if (!(((prev ^ cur) >> i) & 1u))
            continue;
        LOG("button 0x%x %s\n", button_usage[i], down ? "down" : "up");
        if (!((buttons_sent >> i) & 1u))
            continue;
        e = IOHIDEventCreateKeyboardEvent(0, mach_absolute_time(), 0x0c, button_usage[i], down, 0);
        if (!e)
            continue;
        IOHIDEventSetSenderID(e, sender);
        IOHIDEventSystemClientDispatchEvent(client, e);
        CFRelease(e);
    }
}

/* The client's server port; 0 while backboardd is not reachable (same field m0xnu checks). */
static uint32_t client_port(void *c) { return c ? ((const uint32_t *)c)[2] : 0; }

/* When a report really happened.  Both clocks run from the same crystal, so the smallest
 * difference seen is the offset; later arrivals are delay. */
static uint64_t event_time(uint32_t ms)
{
    static uint32_t offset;
    static int have;
    static uint64_t last;
    uint64_t now = mach_absolute_time(), ts;
    uint32_t d = (uint32_t)now - ms_ticks(ms), late;
    if (!have || (int32_t)(d - offset) < 0) {
        offset = d;
        have = 1;
    }
    late = d - offset;
    ts = late < 32768u * 5u ? now - late : now;
    if (ts <= last)
        ts = last + 1u;
    last = ts;
    return ts;
}

/* What "pmset disablesleep 1" does on a Mac. */
static int no_system_sleep(void)
{
    uint32_t root = IOServiceGetMatchingService(kIOMasterPortDefault, IOServiceMatching("IOPMrootDomain"));
    CFTypeRef key = CFStringCreateWithCString(0, "SleepDisabled", 0x08000100u);
    int kr = root && key ? IORegistryEntrySetCFProperty(root, key, kCFBooleanTrue) : -1;
    if (key)
        CFRelease(key);
    if (root)
        IOObjectRelease(root);
    LOG("no system sleep: %x\n", kr);
    return kr;
}

int main(void)
{
    const volatile struct share *sh = (const volatile struct share *)0xffff4e00u;
    const volatile uint32_t *btn = (const volatile uint32_t *)0xffff4fc0u;
    const volatile uint32_t *disp = (const volatile uint32_t *)0xffff4d40u;
    struct finger slot[TP_MAX] = {{0}}, prev[TP_MAX] = {{0}}, t[TP_MAX], one = {0};
    struct rep r[RING];
    /* time-constraint thread, in 32.768 kHz ticks: 2 ms of work every 16 ms, within 6 ms */
    static const uint32_t rt[4] = { 524u, 66u, 197u, 1u };
    uint32_t held = 0, btn_seen = 0, combo = 0, seen = 0, ticks = 0, logged = 0, i, k;
    void *dev, *client = 0;
    int have_seen = 0, rc;

    setpriority(0, 0, -15);
    rc = thread_policy_set(mach_thread_self(), 2u, rt, 4u);
    if (!no_system_sleep())
        buttons_sent = 0xfu;
    dev = make_device();
    LOG("start device=%d share=%x state=%x realtime=%d\n", dev != 0, sh->h.w[W_MAGIC], sh->h.w[W_STATE], rc);
    for (;; ticks++) {
        uint32_t seq, count, total, n;
        usleep(16000);
        if (!client_port(client)) {
            if (ticks % 64u)
                continue;
            if (client)
                CFRelease(client);
            client = IOHIDEventSystemClientCreateWithType(0, 0, 0);
            if (!client_port(client))
                continue;
            LOG("connected after %u polls\n", ticks);
            sender_known = 0;
            find_sender(client);
        } else if (!sender_known && ticks % 256u == 0) {
            find_sender(client);
        }
        if (btn[0] == 0x4a33424eu && btn[2] != btn_seen) {
            /* Replay every state since the last look (up to eight), not only the current one. */
            uint32_t c = btn[2], hist;
            __asm__ volatile("dmb ish" ::: "memory");
            hist = btn[6];
            __asm__ volatile("dmb ish" ::: "memory");
            if (btn[2] == c) {
                for (k = c - btn_seen > 8u ? 8u : c - btn_seen; k--;) {
                    uint32_t now = hist >> (4u * k) & 15u;
                    if (now == held)
                        continue;
                    send_buttons(client, held, now);
                    held = now;
                    if (k)
                        usleep(10000);
                }
                btn_seen = c;
            }
        }
        /* Volume up + home for about 3.5 s: write all files out.  The kernel sees the same hold and
         * restarts into TWRP 10 s after it began (tools/xnushim_j3/buttons.c). */
        if (btn[0] != 0x4a33424eu || btn[1] != 5u)
            combo = 0;
        else if (!combo)
            combo = (uint32_t)mach_absolute_time() | 1u;
        else if ((uint32_t)mach_absolute_time() - combo > 114688u) {
            LOG("restart to TWRP asked\n");
            sync();
            usleep(1000000);
            sync();
            usleep(30000000);
        }
        seq = sh->h.w[W_SEQ];
        total = sh->h.w[W_REPORTS];
        if (sh->h.w[W_MAGIC] != TP_MAGIC || (seq & 1u))
            continue;
        if (!have_seen) {
            have_seen = 1;
            seen = total;
        }
        if (total == seen)
            continue;
        __asm__ volatile("dmb ish" ::: "memory");
        n = total - seen > RING ? RING : total - seen;
        for (k = 0; k < n; k++)
            r[k] = *(const struct rep *)&sh->ring[(total - n + k) % RING];
        count = sh->h.w[W_COUNT];
        for (i = 0; i < TP_MAX; i++)
            t[i] = *(const struct finger *)&sh->h.t[i];
        __asm__ volatile("dmb ish" ::: "memory");
        if (sh->h.w[W_SEQ] != seq)
            continue; /* changed while reading: take it next time */
        if (total - seen > RING && logged < 300) {
            logged++;
            LOG("missed %u reports\n", total - seen - RING);
        }
        seen = total;
        /* No new touches while the screen is dark; a finger that was already down may still go up. */
        if (disp[0] == 0x4a334453u && disp[1]) {
            for (i = 0; i < TP_MAX && !prev[i].down; i++)
                ;
            if (i == TP_MAX)
                continue;
            n = 1;
            for (i = 0; i < TP_MAX; i++)
                slot[i].down = 0;
            send_touch(client, prev, slot, event_time(r[0].ms));
            for (i = 0; i < TP_MAX; i++)
                prev[i] = slot[i];
            continue;
        }
        for (k = 0; k < n; k++) {
            int c = replay_fingers(&r[k], &one);
            if (!replay_send(r, n, k))
                continue;
            if (c >= 0)
                slots_update(slot, &one, (uint32_t)c);
            else if (k + 1u == n && r[k].n <= TP_MAX)
                slots_update(slot, t, count);
            else
                continue;
            send_touch(client, prev, slot, event_time(r[k].ms));
            for (i = 0; i < TP_MAX; i++) {
                if (slot[i].down != prev[i].down && logged < 300) {
                    logged++;
                    LOG("%u finger %u %s x=%u y=%u batch=%u/%u\n", r[k].ms, i + 1u,
                        slot[i].down ? "down" : "up", slot[i].x, slot[i].y, k + 1u, n);
                }
                prev[i] = slot[i];
            }
        }
    }
}
#endif
