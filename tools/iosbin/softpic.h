/* What VectorKit (Maps) leaves to chips of the iPhone 4S that this phone does not have: unpacking JPEG pictures and making them smaller.
 * Here in software, with the system's own ImageIO.  Also unpacking gzip for geod.  Used by j3wifid.c and, on the Mac, by tests/softpic_test.c.
 * Functions are looked up by name (sp_start), so the library needs no more libraries than before. */
#ifdef __LP64__
typedef double sp_float;
#else
typedef float sp_float;
#endif
typedef struct { sp_float x, y, w, h; } sp_rect;
typedef const void *sp_ref;
#define SP_420F 0x34323066u             /* '420f': brightness, and colour at half the size */
#define SP_L565 0x4c353635u             /* 'L565' */
#define SP_BGRA 0x42475241u
#define SP_MAX 2048u                    /* pixels on a side */

static sp_ref (*sp_data)(sp_ref, const unsigned char *, long), (*sp_src)(sp_ref, sp_ref), (*sp_image)(sp_ref, unsigned long, sp_ref),
    (*sp_rgb)(void), (*sp_dict)(sp_ref, long, const void *, const void *), (*sp_num)(sp_ref, long, const void *),
    (*sp_str)(sp_ref, const char *, unsigned), (*sp_get)(sp_ref, sp_ref);
static unsigned long (*sp_iw)(sp_ref), (*sp_ih)(sp_ref);
static sp_ref (*sp_ctx)(void *, unsigned long, unsigned long, unsigned long, unsigned long, sp_ref, unsigned);
static void (*sp_draw)(sp_ref, sp_rect, sp_ref), (*sp_free)(sp_ref), (*sp_set)(sp_ref, sp_ref, sp_ref);
static int (*sp_numget)(sp_ref, long, void *);
static int (*sp_pbmake)(sp_ref, unsigned long, unsigned long, unsigned, sp_ref, sp_ref *), (*sp_pblock)(sp_ref, unsigned long long),
    (*sp_pbunlock)(sp_ref, unsigned long long);
static void *(*sp_pbase)(sp_ref, unsigned long), *(*sp_base)(sp_ref);
static unsigned long (*sp_pbpr)(sp_ref, unsigned long), (*sp_bpr)(sp_ref);
static int (*sp_slock)(sp_ref, unsigned, unsigned *), (*sp_sunlock)(sp_ref, unsigned, unsigned *);
static unsigned long (*sp_splanes)(sp_ref), (*sp_sw)(sp_ref, unsigned long), (*sp_sh)(sp_ref, unsigned long), (*sp_sbpr)(sp_ref, unsigned long),
    (*sp_sbpe)(sp_ref);
static void *(*sp_sbase)(sp_ref, unsigned long);
static void *(*sp_malloc)(unsigned long), (*sp_mfree)(void *);
static const void *sp_kcb, *sp_vcb;
static sp_ref *sp_surfkey;

static int sp_start(void *(*sym)(void *, const char *), void *h)
{
    static const struct { void *to; const char *name; } g[] = {
        { &sp_data, "CFDataCreate" }, { &sp_src, "CGImageSourceCreateWithData" }, { &sp_image, "CGImageSourceCreateImageAtIndex" },
        { &sp_rgb, "CGColorSpaceCreateDeviceRGB" }, { &sp_dict, "CFDictionaryCreateMutable" }, { &sp_num, "CFNumberCreate" },
        { &sp_str, "CFStringCreateWithCString" }, { &sp_get, "CFDictionaryGetValue" }, { &sp_iw, "CGImageGetWidth" },
        { &sp_ih, "CGImageGetHeight" }, { &sp_ctx, "CGBitmapContextCreate" }, { &sp_draw, "CGContextDrawImage" }, { &sp_free, "CFRelease" },
        { &sp_set, "CFDictionarySetValue" }, { &sp_numget, "CFNumberGetValue" }, { &sp_pbmake, "CVPixelBufferCreate" },
        { &sp_pblock, "CVPixelBufferLockBaseAddress" }, { &sp_pbunlock, "CVPixelBufferUnlockBaseAddress" },
        { &sp_pbase, "CVPixelBufferGetBaseAddressOfPlane" }, { &sp_base, "CVPixelBufferGetBaseAddress" },
        { &sp_pbpr, "CVPixelBufferGetBytesPerRowOfPlane" }, { &sp_bpr, "CVPixelBufferGetBytesPerRow" }, { &sp_slock, "IOSurfaceLock" },
        { &sp_sunlock, "IOSurfaceUnlock" }, { &sp_splanes, "IOSurfaceGetPlaneCount" }, { &sp_sw, "IOSurfaceGetWidthOfPlane" },
        { &sp_sh, "IOSurfaceGetHeightOfPlane" }, { &sp_sbpr, "IOSurfaceGetBytesPerRowOfPlane" }, { &sp_sbpe, "IOSurfaceGetBytesPerElement" },
        { &sp_sbase, "IOSurfaceGetBaseAddressOfPlane" }, { &sp_malloc, "malloc" }, { &sp_mfree, "free" },
        { &sp_kcb, "kCFTypeDictionaryKeyCallBacks" }, { &sp_vcb, "kCFTypeDictionaryValueCallBacks" },
        { &sp_surfkey, "kCVPixelBufferIOSurfacePropertiesKey" },
    };
    unsigned i;
    for (i = 0; i < sizeof(g) / sizeof(g[0]); i++)
        if (!(*(void **)g[i].to = sym(h, g[i].name)))
            return (int)i + 1;
    return 0;
}

/* The processor has no divide instruction and the library brings no helper. */
static unsigned sp_div(unsigned n, unsigned d)
{
    unsigned q = 0, bit = 1;
    if (!d)
        return 0;
    if (!(d & (d - 1u)))                /* the usual case here: 2, 4, 16 */
        return n >> __builtin_ctz(d);
    while (d <= n && !(d >> 31)) { d <<= 1; bit <<= 1; }
    for (; bit; bit >>= 1, d >>= 1)
        if (n >= d) { n -= d; q |= bit; }
    return q;
}

static unsigned char sp_clip(int v) { return v < 0 ? 0 : v > 255 ? 255 : (unsigned char)v; }

/* BGRX lines to '420f', full range, as in a JPEG */
static void sp_to_420(const unsigned char *p, unsigned long pb, unsigned w, unsigned h, unsigned char *y, unsigned long yb, unsigned char *c, unsigned long cb)
{
    unsigned i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            const unsigned char *q = p + j * pb + i * 4u;
            y[j * yb + i] = (unsigned char)((19595u * q[2] + 38470u * q[1] + 7471u * q[0] + 32768u) >> 16);
        }
    for (j = 0; j < (h + 1u) / 2u; j++)
        for (i = 0; i < (w + 1u) / 2u; i++) {
            unsigned x1 = i * 2u + 1u < w ? 4u : 0u;
            const unsigned char *a = p + j * 2u * pb + i * 8u, *b = j * 2u + 1u < h ? a + pb : a;
            int r = a[2] + a[2 + x1] + b[2] + b[2 + x1], g = a[1] + a[1 + x1] + b[1] + b[1 + x1], l = a[0] + a[x1] + b[0] + b[x1];
            c[j * cb + i * 2u] = sp_clip(((-11059 * r - 21709 * g + 32768 * l + 131072) >> 18) + 128);
            c[j * cb + i * 2u + 1u] = sp_clip(((32768 * r - 27439 * g - 5329 * l + 131072) >> 18) + 128);
        }
}
static void sp_to_565(const unsigned char *p, unsigned long pb, unsigned w, unsigned h, unsigned char *d, unsigned long db)
{
    unsigned i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            const unsigned char *q = p + j * pb + i * 4u;
            unsigned v = ((q[2] * 31u + 127u) / 255u) << 11 | ((q[1] * 63u + 127u) / 255u) << 5 | (q[0] * 31u + 127u) / 255u;
            d[j * db + i * 2u] = (unsigned char)v;
            d[j * db + i * 2u + 1u] = (unsigned char)(v >> 8);
        }
}

/* A JPEG as a picture the graphics chip can use; 0, or what failed.  *out belongs to the caller. */
static int sp_decode(sp_ref data, unsigned fmt, sp_ref *out)
{
    sp_ref src = 0, img = 0, rgb = 0, ctx = 0, attr = 0, none = 0, pb = 0;
    unsigned char *mem = 0;
    unsigned w = 0, h = 0;
    int err = 1;
    *out = 0;
    if (fmt != SP_420F && fmt != SP_L565)
        return 9;
    if (!data || !(src = sp_src(data, 0)) || !(img = sp_image(src, 0, 0)))
        goto end;
    w = (unsigned)sp_iw(img);
    h = (unsigned)sp_ih(img);
    err = 2;
    if (!w || !h || w > SP_MAX || h > SP_MAX || !(mem = sp_malloc((unsigned long)w * h * 4u)))
        goto end;
    err = 3;
    if (!(rgb = sp_rgb()) || !(ctx = sp_ctx(mem, w, h, 8, w * 4ul, rgb, 0x2006u)))      /* blue first, fourth byte unused */
        goto end;
    sp_draw(ctx, (sp_rect){ 0, 0, (sp_float)w, (sp_float)h }, img);
    err = 4;
    if (!(attr = sp_dict(0, 0, sp_kcb, sp_vcb)) || !(none = sp_dict(0, 0, sp_kcb, sp_vcb)))
        goto end;
    sp_set(attr, *sp_surfkey, none);
    if (sp_pbmake(0, w, h, fmt, attr, &pb) || !pb)
        goto end;
    err = 5;
    if (sp_pblock(pb, 0))
        goto end;
    if (fmt == SP_420F)
        sp_to_420(mem, w * 4ul, w, h, sp_pbase(pb, 0), sp_pbpr(pb, 0), sp_pbase(pb, 1), sp_pbpr(pb, 1));
    else
        sp_to_565(mem, w * 4ul, w, h, sp_base(pb), sp_bpr(pb));
    sp_pbunlock(pb, 0);
    *out = pb;
    pb = 0;
    err = 0;
end:
    if (pb) sp_free(pb);
    if (none) sp_free(none);
    if (attr) sp_free(attr);
    if (ctx) sp_free(ctx);
    if (rgb) sp_free(rgb);
    if (mem) sp_mfree(mem);
    if (img) sp_free(img);
    if (src) sp_free(src);
    return err;
}

/* One plane: each new point is the average of the points it stands for.  ch: 1, 2 or 4 bytes a point; 0: 16 bits, 5-6-5. */
static void sp_shrink(const unsigned char *s, unsigned long sb, unsigned sw, unsigned sh, unsigned char *d, unsigned long db, unsigned dw, unsigned dh, unsigned ch)
{
    unsigned x, y, i, j, k, n = ch ? ch : 2u;
    for (y = 0; y < dh; y++) {
        unsigned y0 = y * sh / dh, y1 = (y + 1u) * sh / dh;
        if (y1 <= y0) y1 = y0 + 1u;
        for (x = 0; x < dw; x++) {
            unsigned x0 = x * sw / dw, x1 = (x + 1u) * sw / dw, sum[4] = { 0, 0, 0, 0 }, cnt;
            unsigned char *q = d + y * db + x * n;
            if (x1 <= x0) x1 = x0 + 1u;
            cnt = (x1 - x0) * (y1 - y0);
            for (j = y0; j < y1; j++)
                for (i = x0; i < x1; i++) {
                    const unsigned char *p = s + j * sb + i * n;
                    if (ch)
                        for (k = 0; k < ch; k++)
                            sum[k] += p[k];
                    else {
                        unsigned v = p[0] | (unsigned)p[1] << 8;
                        sum[0] += v >> 11; sum[1] += v >> 5 & 63u; sum[2] += v & 31u;
                    }
                }
            for (k = 0; k < 4; k++)
                sum[k] = (sum[k] + cnt / 2u) / cnt;
            if (ch)
                for (k = 0; k < ch; k++)
                    q[k] = (unsigned char)sum[k];
            else {
                unsigned v = sum[0] << 11 | sum[1] << 5 | sum[2];
                q[0] = (unsigned char)v; q[1] = (unsigned char)(v >> 8);
            }
        }
    }
}

/* The scaler: all of src into the rectangle r (x, y, width, height) of dst.  0, or what does not fit. */
static int sp_scale(sp_ref src, sp_ref dst, const unsigned *r)
{
    unsigned long planes, p;
    unsigned dw, dh, bpe;
    int err = 0;
    if (!src || !dst)
        return 1;
    planes = sp_splanes(src);
    bpe = (unsigned)sp_sbpe(src);
    dw = (unsigned)sp_sw(dst, 0);
    dh = (unsigned)sp_sh(dst, 0);
    if (planes != sp_splanes(dst) || planes > 2 || planes == 1 || (!planes && (bpe != (unsigned)sp_sbpe(dst) || (bpe != 2u && bpe != 4u))))
        return 2;
    if (!r[2] || !r[3] || r[0] > dw || r[2] > dw - r[0] || r[1] > dh || r[3] > dh - r[1])
        return 3;
    if (sp_slock(src, 1, 0))
        return 4;
    if (sp_slock(dst, 0, 0)) {
        sp_sunlock(src, 1, 0);
        return 5;
    }
    for (p = 0; p < (planes ? planes : 1ul); p++) {
        unsigned ch = planes ? (unsigned)p + 1u : bpe == 2u ? 0u : 4u, half = (unsigned)p;
        unsigned x = r[0] >> half, y = r[1] >> half, w = r[2] >> half, h = r[3] >> half;
        const unsigned char *s = sp_sbase(src, p);
        unsigned char *d = sp_sbase(dst, p);
        if (!s || !d || x + w > sp_sw(dst, p) || y + h > sp_sh(dst, p))
            err = 6;
        else
            sp_shrink(s, sp_sbpr(src, p), (unsigned)sp_sw(src, p), (unsigned)sp_sh(src, p),
                      d + y * sp_sbpr(dst, p) + x * (ch ? ch : 2u), sp_sbpr(dst, p), w, h, ch);
    }
    sp_sunlock(dst, 0, 0);
    sp_sunlock(src, 1, 0);
    return err;
}

/* gzip: the whole of `in`, at most `max` bytes.  The result is for sp_mfree; 0 if anything is wrong (zlib compares length and checksum). */
struct sp_z { const unsigned char *in; unsigned n; unsigned long tn; unsigned char *out; unsigned on; unsigned long ton; const char *msg; void *st, *a, *f, *o; int ty; unsigned long ad, re; };
static unsigned char *sp_gunzip(void *(*sym)(void *, const char *), void *h, const unsigned char *in, unsigned n, unsigned max, unsigned *len)
{
    static int (*init)(struct sp_z *, int, const char *, int), (*go)(struct sp_z *, int), (*end)(struct sp_z *);
    static void *(*get)(unsigned long), *(*again)(void *, unsigned long), (*drop)(void *);
    struct sp_z z = { 0 };
    unsigned size;
    unsigned char *o, *t;
    int e;
    if (!(*(void **)&init = sym(h, "inflateInit2_")) || !(*(void **)&go = sym(h, "inflate")) || !(*(void **)&end = sym(h, "inflateEnd")) ||
        !(*(void **)&get = sym(h, "malloc")) || !(*(void **)&again = sym(h, "realloc")) || !(*(void **)&drop = sym(h, "free")))
        return 0;
    if (n < 18u || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8 || n > max)
        return 0;
    size = n * 4u < max ? n * 4u : max;
    if (!(o = get(size)))
        return 0;
    z.in = in; z.n = n; z.out = o; z.on = size;
    if (init(&z, 31, "1.2.5", (int)sizeof(z))) {
        drop(o);
        return 0;
    }
    while (!(e = go(&z, 0)) && !z.on && size < max) {
        unsigned was = size;
        size = size < max / 2u ? size * 2u : max;
        if (!(t = again(o, size)))
            break;
        o = t; z.out = o + was; z.on = size - was;
    }
    end(&z);
    *len = size - z.on;
    if (e != 1 || z.n) {                /* 1: complete */
        drop(o);
        return 0;
    }
    return o;
}
