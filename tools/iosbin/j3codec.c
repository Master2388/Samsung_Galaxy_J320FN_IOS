/* /Library/Audio/Plug-Ins/HAL/J3Codec.pdev (Run 233): the sound device "Codec", the name under which iOS looks for the phone's sound chip.
 * CoreAudio loads it into mediaserverd.  It mixes what iOS wants to play to one channel and gives it
 * to our kernel, which owns the speaker and limits the level (Run 237, tools/xnushim_j3/sound.c).  iOS's volume is applied here (Run 238).  Its
 * microphone gives silence (Run 234; iOS wants one).  The samples come with WriteToStream, in CoreAudio's own buffer; nothing calls
 * AcquireIOBufferForStream (Run 235).  Log: the program's error output
 * (j3media.log), with every question that it could not answer. */
extern long write(int, const void *, unsigned long);
extern void *dlsym(void *, const char *);
static const void *cc_text(unsigned which);
#include "j3codec.h"

static const void *(*cf_str)(const void *, const char *, uint32_t);
static int (*ao_create)(void *, uint32_t, uint32_t, uint32_t *);
static uint64_t (*p_now)(void);
static int (*p_base)(uint32_t *);
static struct host { int (*f0)(void); int (*added)(struct host *, uint32_t, const uint32_t *); int (*gone)(struct host *, uint32_t, const uint32_t *); void *f3;
                     void *plug; void *f5; int (*parts)(struct host *, uint32_t, uint32_t, const uint32_t *, uint32_t, const uint32_t *); } *host;
static struct cc_clock clk;
static int (*vm_copy_out)(uint32_t, uint32_t, uint32_t, void *, uint32_t *);
static const uint32_t *my_task;
static uint32_t spare[CC_FRAMES], calls[2], taken[2], bad[2], loudest, asked;

static const void *cc_text(unsigned which)
{
    static const char *const t[6] = { "Codec", "J3", "Codec", "Speaker", "Microphone", "/Library/Audio/Plug-Ins/HAL/J3Codec.pdev" };
    return cf_str(0, t[which < 6 ? which : 0], 0x08000100u);
}
static void say(const char *s, const uint32_t *v, uint32_t n, uint32_t letters)       /* the first values as letters */
{
    char l[160];
    uint32_t i, k = 0;
    int b;
    while (*s && k < 60) l[k++] = *s++;
    for (i = 0; i < n && k < 140; i++) {
        l[k++] = ' ';
        if (i < letters)
            for (b = 24; b >= 0; b -= 8) { char c = (char)(v[i] >> b); l[k++] = c >= ' ' && c < 127 ? c : '.'; }
        else
            for (b = 28; b >= 0; b -= 4) l[k++] = "0123456789abcdef"[v[i] >> b & 15];
    }
    l[k++] = '\n';
    (void)write(2, l, k);
}
static void not_known(uint32_t id, const struct cc_addr *a, const char *how)
{
    static uint32_t seen[96];
    uint32_t i, v[4] = { a->what, a->scope, a->element, id };
    for (i = 0; i < asked && i < 96; i++)
        if (seen[i] == (a->what ^ id << 1))
            return;
    if (asked < 96) {
        seen[asked++] = a->what ^ id << 1;
        say(how, v, 4, 2);
    }
}

/* A call to our kernel: selector 53 of the graphics service (tools/xnushim_j3/mali.c).  op: 0 stop, 1 start, 2 samples. */
static uint32_t speaker, told[4];
static int (*k_call)(uint32_t, uint32_t, const uint64_t *, uint32_t, const void *, uint32_t, uint64_t *, uint32_t *, void *, uint32_t *);
static void speaker_open(void)
{
    static uint32_t tries;
    void *d = (void *)-2, *(*matching)(const char *);
    uint32_t (*find)(uint32_t, void *), svc, w[2] = { 0, 0 };
    int (*open)(uint32_t, uint32_t, uint32_t, uint32_t *);
    if (speaker || !my_task || tries >= 5)
        return;
    tries++;
    *(void **)&matching = dlsym(d, "IOServiceMatching");
    *(void **)&find = dlsym(d, "IOServiceGetMatchingService");
    *(void **)&open = dlsym(d, "IOServiceOpen");
    *(void **)&k_call = dlsym(d, "IOConnectCallMethod");
    if (!matching || !find || !open || !k_call) {
        say("J3C no IOKit", 0, 0, 0);
        return;
    }
    w[0] = svc = find(0, matching("SGXDriver543"));
    if (svc)
        w[1] = (uint32_t)open(svc, *my_task, 0, &speaker);
    say("J3C speaker", w, 2, 0);
}
static void speaker_call(uint32_t op, const void *pcm, uint32_t bytes)
{
    static uint32_t errors;
    uint64_t in = op, out[4] = { 0, 0, 0, 0 };
    uint32_t n = 4, i, e;
    if (!speaker)
        return;
    e = (uint32_t)k_call(speaker, 53, &in, 1, pcm, bytes, out, &n, 0, 0);
    if (e) {
        if (errors++ < 8) say("J3C speaker error", (const uint32_t[2]) { op, e }, 2, 0);
        return;
    }
    for (i = 0; i < 4; i++)
        told[i] = (uint32_t)out[i];
}

int PhysicalDevicePlugIn_Initialize(struct host *h)
{
    static uint32_t base[2];
    void *d = (void *)-2;
    int e;
    *(void **)&cf_str = dlsym(d, "CFStringCreateWithCString");
    *(void **)&ao_create = dlsym(d, "AudioObjectCreate");
    *(void **)&p_now = dlsym(d, "mach_absolute_time");
    *(void **)&p_base = dlsym(d, "mach_timebase_info");
    *(void **)&vm_copy_out = dlsym(d, "vm_read_overwrite");
    *(void **)&my_task = dlsym(d, "mach_task_self_");
    if (!cf_str || !ao_create || !p_now || !p_base || p_base(base) || !base[0] || !base[1]) {
        say("J3C cannot start", 0, 0, 0);
        return (int)CC('w', 'h', 'a', 't');
    }
    host = h;
    cc_clock_start(&clk, p_now(), base[0], base[1]);
    if (!(e = ao_create(h->plug, 1, CC('a', 'd', 'e', 'v'), &cc_id.device)) &&
        !(e = ao_create(h->plug, cc_id.device, CC('a', 's', 't', 'r'), &cc_id.stream)) &&
        !(e = ao_create(h->plug, cc_id.device, CC('d', 's', 'r', 'c'), &cc_id.output)) &&
        !(e = ao_create(h->plug, cc_id.device, CC('a', 's', 't', 'r'), &cc_id.in_stream)) &&
        !(e = ao_create(h->plug, cc_id.device, CC('d', 's', 'r', 'c'), &cc_id.input)) && !(e = h->added(h, 1, &cc_id.device))) {
        const uint32_t part[4] = { cc_id.stream, cc_id.output, cc_id.in_stream, cc_id.input };
        uint32_t i, r;
        for (i = 0; i < 4; i++)
            if ((r = (uint32_t)h->parts(h, cc_id.device, 1, &part[i], 0, 0))) { say("J3C part", (const uint32_t[2]) { i, r }, 2, 0); e = (int)r; }
    }
    { uint32_t v[6] = { (uint32_t)e, cc_id.device, cc_id.stream, cc_id.output, cc_id.in_stream, cc_id.input }; say("J3C device made", v, 6, 0); say("J3C clock", base, 2, 0); }
    return e;
}
int PhysicalDevicePlugIn_Teardown(void) { say("J3C end", 0, 0, 0); return 0; }
int PhysicalDevicePlugIn_PerformDeviceConfigChange(void) { return 0; }
int PhysicalDevicePlugIn_ObjectHasProperty(uint32_t id, const struct cc_addr *a)
{
    int yes = !cc_answer(id, a, 0, 0, 0);
    if (!yes) not_known(id, a, "J3C has not");
    return yes;
}
int PhysicalDevicePlugIn_ObjectIsPropertySettable(uint32_t id, const struct cc_addr *a, unsigned char *yes)
{
    (void)id;
    *yes = (unsigned char)cc_settable(a->what);
    return 0;
}
int PhysicalDevicePlugIn_ObjectGetPropertyDataSize(uint32_t id, const struct cc_addr *a, uint32_t qn, const void *q, uint32_t *size)
{
    (void)qn; (void)q;
    return (int)cc_answer(id, a, 0, 0, size);
}
int PhysicalDevicePlugIn_ObjectGetPropertyData(uint32_t id, const struct cc_addr *a, uint32_t qn, const void *q, uint32_t *size, void *to)
{
    int e = (int)cc_answer(id, a, *size, to, size);
    (void)qn; (void)q;
    if (e) not_known(id, a, "J3C no answer");
    return e;
}
int PhysicalDevicePlugIn_ObjectSetPropertyData(uint32_t id, const struct cc_addr *a, uint32_t qn, const void *q, uint32_t n, const void *v)
{
    static uint32_t said;
    uint32_t w[5] = { a->what, a->scope, id, n, n >= 4 && v ? *(const uint32_t *)v : 0 };
    (void)qn; (void)q;
    static uint32_t runs;
    if (a->what == CC('g', 'o', 'i', 'n')) {
        uint32_t r[10] = { w[4], runs++, (uint32_t)p_now(), calls[0], taken[0], calls[1], taken[1], loudest, cc_now.volume, cc_now.mute };
        if (n >= 4 && v) {
            if (w[4]) speaker_open();
            speaker_call(w[4] != 0, 0, 0);
        }
        if (runs < 200) say("J3C run", r, 10, 0);
        if (w[4]) loudest = 0;          /* each stretch by itself */        /* on or off, how often, ticks, then calls and samples so far: played, recorded */
    } else if (said < 40) { said++; say("J3C set", w, 5, 2); }
    return (int)cc_set(id, a, n, v);
}
int PhysicalDevicePlugIn_GetZeroTimeStamp(uint32_t id, double *samples, uint64_t *time, uint64_t *seed)
{
    (void)id;
    cc_clock_go(&clk, p_now());
    *samples = (double)clk.periods * (double)CC_PERIOD;
    *time = clk.at;
    *seed = 0;
    return 0;
}
int PhysicalDevicePlugIn_BeginIOCycle(void) { return 0; }
int PhysicalDevicePlugIn_EndIOCycle(void) { return 0; }
int PhysicalDevicePlugIn_AcquireIOBufferForStream(void) { return (int)CC('u', 'n', 'o', 'p'); }
int PhysicalDevicePlugIn_ReleaseIOBufferForStream(void) { return 0; }

/* Is this really a buffer?  The kernel tries to copy it, once for every new address, so that a wrong guess is a line in the log and not a crash. */
static int readable(uint32_t in, const void *buf, uint32_t frames)
{
    static const void *known[2][4];
    static uint32_t known_frames[2][4], next[2];
    uint32_t i, got = 0, n = frames * 4;
    if (!buf || !frames || frames > CC_FRAMES)
        return 0;
    for (i = 0; i < 4; i++)
        if (known[in][i] == buf && known_frames[in][i] >= frames)
            return 1;
    if (!vm_copy_out || !my_task || vm_copy_out(*my_task, (uint32_t)(unsigned long)buf, n, spare, &got) || got != n)
        return 0;
    i = next[in]++ & 3;
    known[in][i] = buf;
    known_frames[in][i] = frames;
    return 1;
}
/* when = CoreAudio's time stamp (first the place in samples, as a double); x4 to x7 belong to the program and are not used. */
static int transfer(uint32_t in, uint32_t id, uint32_t stream, uint32_t frames, const double *when, uint32_t x4, uint32_t x5, uint32_t x6, uint32_t x7, uint32_t *buf)
{
    static uint32_t heard;
    uint32_t i, ok = (uint32_t)readable(in, buf, frames);
    if (!calls[in] || (!ok && bad[in] < 4)) {
        uint32_t w[10] = { in, id, stream, frames, (uint32_t)(unsigned long)when, x4, x5, x6, x7, (uint32_t)(unsigned long)buf };
        say(ok ? "J3C first buffer" : "J3C bad buffer", w, 10, 0);
    }
    calls[in]++;
    if (!ok) {
        bad[in]++;
        return 0;
    }
    taken[in] += frames;
    if (in) {
        for (i = 0; i < frames; i++)
            ((volatile uint32_t *)buf)[i] = 0;
        return 0;
    }
    for (i = 0; speaker && i + 2 <= frames; i += 1024) {
        static uint32_t gain;
        int16_t one[1024];
        uint32_t next = cc_gain(cc_now.volume, cc_now.mute);
        uint32_t k = frames - i > 1024 ? 1024 : (frames - i) & ~1u;
        cc_mono(one, buf + i, k, gain, next);
        gain = next;
        speaker_call(2, one, k * 2);
    }
    i = cc_loudest(buf, frames);
    if (i > loudest)
        loudest = i;
    if (i && heard < 3) {               /* a few real samples show whether the format is the one that we asked for */
        heard++;
        say("J3C samples", buf + (frames > 8 ? frames - 8 : 0), frames > 8 ? 8 : frames, 0);
    }
    if (!(calls[0] & 255)) {            /* now and then: ticks, calls, loudest since the last line, size, place, then what the kernel said */
        uint32_t w[9] = { (uint32_t)p_now(), calls[0], loudest, frames, when ? (uint32_t)*when : 0, told[0], told[1], told[2], told[3] };
        say("J3C sound", w, 9, 0);
        loudest = 0;
    }
    return 0;
}
int PhysicalDevicePlugIn_ReadFromStream(uint32_t id, uint32_t stream, uint32_t frames, const double *when, uint32_t x4, uint32_t x5, uint32_t x6, uint32_t x7, uint32_t *buf)
{
    return transfer(1, id, stream, frames, when, x4, x5, x6, x7, buf);
}
int PhysicalDevicePlugIn_WriteToStream(uint32_t id, uint32_t stream, uint32_t frames, const double *when, uint32_t x4, uint32_t x5, uint32_t x6, uint32_t x7, uint32_t *buf)
{
    return transfer(0, id, stream, frames, when, x4, x5, x6, x7, buf);
}
