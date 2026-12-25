/* /Library/Audio/Plug-Ins/HAL/J3Codec.pdev (Run 233): the sound device "Codec", the name under which iOS looks for the phone's sound chip.
 * CoreAudio loads it into mediaserverd.  Silent so far: it takes what iOS wants to play and counts it, and its
 * microphone gives silence (Run 234; iOS wants one).  Log: the program's error output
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
static uint32_t pcm[2][CC_FRAMES], held[2], held_frames, writes, taken, loudest, asked;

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

int PhysicalDevicePlugIn_Initialize(struct host *h)
{
    static uint32_t base[2];
    void *d = (void *)-2;
    int e;
    *(void **)&cf_str = dlsym(d, "CFStringCreateWithCString");
    *(void **)&ao_create = dlsym(d, "AudioObjectCreate");
    *(void **)&p_now = dlsym(d, "mach_absolute_time");
    *(void **)&p_base = dlsym(d, "mach_timebase_info");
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
        uint32_t r[4] = { w[4], runs++, writes, taken };        /* on or off, how often, calls and samples so far */
        if (runs < 200) say("J3C run", r, 4, 0);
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
/* The place of the last argument is the one that Apple's dummy device uses; the ones before it are not known and not used. */
int PhysicalDevicePlugIn_AcquireIOBufferForStream(uint32_t id, uint32_t stream, uint32_t frames, uint32_t x3, uint32_t x4, uint32_t x5, uint32_t x6, uint32_t x7, void **buf)
{
    static uint32_t said[2];
    uint32_t w[8] = { id, stream, frames, x3, x4, x5, x6, x7 }, in = stream == cc_id.in_stream, i;
    if (!said[in]) { said[in] = 1; say("J3C first buffer", w, 8, 0); }
    if (held[in])
        return (int)CC('u', 'n', 'o', 'p');
    if (frames > CC_FRAMES)
        return (int)CC_SIZE;
    held[in] = 1;
    if (!in)
        held_frames = frames;
    for (i = 0; in && i < frames; i++)
        ((volatile uint32_t *)pcm[1])[i] = 0;
    *buf = pcm[in];
    return 0;
}
int PhysicalDevicePlugIn_ReleaseIOBufferForStream(uint32_t id, uint32_t stream, uint32_t x2, uint32_t x3, uint32_t x4, uint32_t x5, uint32_t x6, uint32_t x7, void *buf)
{
    (void)id; (void)stream; (void)x2; (void)x3; (void)x4; (void)x5; (void)x6; (void)x7;
    if (buf == pcm[0]) held[0] = 0;
    if (buf == pcm[1]) held[1] = 0;
    return 0;
}
int PhysicalDevicePlugIn_ReadFromStream(void) { return 0; }         /* the buffer is already silent */
int PhysicalDevicePlugIn_WriteToStream(void)
{
    uint32_t i, n = held_frames <= CC_FRAMES ? held_frames : 0;
    for (i = 0; i < n; i++) {
        int32_t l = (int16_t)pcm[0][i], r = (int16_t)(pcm[0][i] >> 16);
        if (l < 0) l = -l;
        if (r < 0) r = -r;
        if ((uint32_t)l > loudest) loudest = (uint32_t)l;
        if ((uint32_t)r > loudest) loudest = (uint32_t)r;
    }
    taken += n;
    if (!(writes++ & 511)) {            /* now and then: calls, samples, loudest so far */
        uint32_t w[4] = { writes, taken, loudest, n };
        say("J3C sound", w, 4, 0);
        loudest = 0;
    }
    return 0;
}
