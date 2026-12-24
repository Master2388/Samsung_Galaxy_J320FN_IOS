/* On the Mac, with its own ImageIO, CoreVideo, IOSurface and zlib:
 * cc -O2 tests/softpic_test.c -framework CoreGraphics -framework ImageIO -framework CoreVideo -framework IOSurface -framework CoreFoundation -lz */
#include <assert.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include <ImageIO/ImageIO.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurface.h>
#include "../tools/iosbin/softpic.h"
static int near(int a, int b, int d) { return abs(a - b) <= d; }
static CFDataRef jpeg(unsigned w, unsigned h)   /* left red, right blue, lower half darker */
{
    unsigned char *m = malloc(w * h * 4);
    CGColorSpaceRef c = CGColorSpaceCreateDeviceRGB();
    CFMutableDataRef d = CFDataCreateMutable(0, 0);
    for (unsigned i = 0; i < w * h; i++) {
        unsigned v = i / w < h / 2 ? 255 : 100, l = i % w < w / 2;
        m[i * 4] = l ? 0 : v; m[i * 4 + 1] = 0; m[i * 4 + 2] = l ? v : 0; m[i * 4 + 3] = 255;
    }
    CGContextRef x = CGBitmapContextCreate(m, w, h, 8, w * 4, c, 0x2006);
    CGImageRef g = CGBitmapContextCreateImage(x);
    CGImageDestinationRef t = CGImageDestinationCreateWithData(d, CFSTR("public.jpeg"), 1, 0);
    CGImageDestinationAddImage(t, g, 0); assert(CGImageDestinationFinalize(t));
    CFRelease(t); CFRelease(g); CFRelease(x); CFRelease(c); free(m);
    return d;
}
static void rgb(const unsigned char *y, unsigned long yb, const unsigned char *c, unsigned long cb, unsigned i, unsigned j, int *o)
{
    int Y = y[j * yb + i], U = c[j / 2 * cb + i / 2 * 2] - 128, V = c[j / 2 * cb + i / 2 * 2 + 1] - 128;
    o[0] = Y + (int)(1.402 * V); o[1] = Y - (int)(.344 * U + .714 * V); o[2] = Y + (int)(1.772 * U);
}
static IOSurfaceRef surf565(int n)
{
    int two = 2; unsigned f = SP_L565;
    CFNumberRef v[4] = { CFNumberCreate(0, 3, &n), CFNumberCreate(0, 3, &n), CFNumberCreate(0, 3, &two), CFNumberCreate(0, 3, &f) };
    const void *k[4] = { kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfacePixelFormat };
    return IOSurfaceCreate(CFDictionaryCreate(0, k, (const void **)v, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
}
int main(void)
{
    int miss = sp_start(dlsym, RTLD_DEFAULT), o[3];
    if (miss) { printf("missing %d\n", miss); return 1; }
    for (unsigned i = 0; i < 2000000; i++) {
        unsigned x = i * 2654435761u, y = (i * 40503u * 65537u) >> (i % 32); if (!y) y = 1;
        assert(sp_div(x, y) == x / y);
    }
    assert(sp_div(~0u, ~0u) == 1 && sp_div(~0u, 1) == ~0u && sp_div(~0u, 3) == ~0u / 3 && sp_div(0x80000000u, 0x80000001u) == 0 && sp_div(5, 0) == 0);
    CFDataRef d = jpeg(256, 256);
    sp_ref a = 0, b = 0;
    int e1 = sp_decode(d, SP_420F, &a), e2 = sp_decode(d, SP_L565, &b);
    if (e2 == 4) e2 = 0;                /* macOS has no such CVPixelBuffer; iOS 9 does */
    if (e1 || e2) { printf("decode %d %d\n", e1, e2); return 1; }
    sp_ref no; assert(sp_decode(d, SP_BGRA, &no) == 9 && !no);
    CFDataRef junk = CFDataCreate(0, (const UInt8 *)"not a picture", 13);
    sp_ref n = (sp_ref)1; assert(sp_decode(junk, SP_420F, &n) == 1 && !n); assert(sp_decode(0, SP_420F, &n) == 1 && !n);
    CFDataRef cut = CFDataCreate(0, CFDataGetBytePtr(d), CFDataGetLength(d) / 2); (void)sp_decode(cut, SP_420F, &n); if (n) CFRelease(n);
    IOSurfaceRef sa = CVPixelBufferGetIOSurface((CVPixelBufferRef)a), sb = surf565(256);
    (void)b;
    assert(sa && sb && IOSurfaceGetPlaneCount(sa) == 2 && IOSurfaceGetBytesPerElement(sb) == 2);
    /* four tiles into one of 256 x 256, as mipmapIntoMipChain does, then once more to 128 */
    CVPixelBufferRef c, e;
    CFMutableDictionaryRef at = (CFMutableDictionaryRef)sp_dict(0, 0, sp_kcb, sp_vcb), em = (CFMutableDictionaryRef)sp_dict(0, 0, sp_kcb, sp_vcb);
    CFDictionarySetValue(at, kCVPixelBufferIOSurfacePropertiesKey, em);
    assert(!CVPixelBufferCreate(0, 256, 256, SP_420F, at, &c) && !CVPixelBufferCreate(0, 128, 128, SP_420F, at, &e));
    IOSurfaceRef sc = CVPixelBufferGetIOSurface(c), se = CVPixelBufferGetIOSurface(e), sf = surf565(128);
    static unsigned char px[256 * 256 * 4];
    for (unsigned i = 0; i < 256 * 256; i++) { unsigned v = i / 256 < 128 ? 255 : 100, l = i % 256 < 128; px[i * 4] = l ? 0 : v; px[i * 4 + 2] = l ? v : 0; }
    IOSurfaceLock(sb, 0, 0); sp_to_565(px, 1024, 256, 256, IOSurfaceGetBaseAddress(sb), IOSurfaceGetBytesPerRow(sb)); IOSurfaceUnlock(sb, 0, 0);
    for (unsigned i = 0; i < 4; i++) { unsigned r[4] = { i % 2 * 128, i / 2 * 128, 128, 128 }; assert(!sp_scale(sa, sc, r)); }
    unsigned all[4] = { 0, 0, 128, 128 }, over[4] = { 128, 0, 129, 128 }, wrap[4] = { 0xffffffffu, 0, 2, 2 };
    assert(!sp_scale(sc, se, all) && !sp_scale(sb, sf, all));
    assert(sp_scale(sa, sc, over) == 3 && sp_scale(sa, sc, wrap) == 3 && sp_scale(sa, sf, all) == 2 && sp_scale(0, sf, all) == 1 && sp_scale(sa, 0, all) == 1);
    const struct { IOSurfaceRef s; unsigned k; } t[2] = { { sa, 1 }, { sc, 2 } };
    for (unsigned q = 0; q < 2; q++) {
        IOSurfaceLock(t[q].s, 1, 0);
        for (unsigned j = 0; j < t[q].k; j++) for (unsigned i = 0; i < t[q].k; i++) {
            unsigned z = 256 / t[q].k; int bad = 0;
            for (unsigned p = 0; p < 4; p++) {
                rgb(IOSurfaceGetBaseAddressOfPlane(t[q].s, 0), IOSurfaceGetBytesPerRowOfPlane(t[q].s, 0), IOSurfaceGetBaseAddressOfPlane(t[q].s, 1),
                    IOSurfaceGetBytesPerRowOfPlane(t[q].s, 1), i * z + z / 4 + p % 2 * z / 2, j * z + z / 4 + p / 2 * z / 2, o);
                int v = p / 2 ? 100 : 255;
                bad |= !near(o[0], p % 2 ? 0 : v, 12) || !near(o[1], 0, 12) || !near(o[2], p % 2 ? v : 0, 12);
            }
            assert(!bad);
        }
        IOSurfaceUnlock(t[q].s, 1, 0);
    }
    IOSurfaceLock(sf, 1, 0);
    { const unsigned char *p = IOSurfaceGetBaseAddress(sf); unsigned long r = IOSurfaceGetBytesPerRow(sf);
      unsigned l = p[32 * r + 64] | p[32 * r + 65] << 8, m = p[96 * r + 192] | p[96 * r + 193] << 8;
      assert((l >> 11) >= 29 && (l & 31) <= 2 && (m >> 11) <= 2 && near(m & 31, 12, 2)); }
    IOSurfaceUnlock(sf, 1, 0);
    /* gzip: right, cut off, damaged, followed by more, and too large */
    static unsigned char in[300000], z[310000]; unsigned sizes[] = { 0, 30, 5000, 300000 }, len;
    for (unsigned i = 0; i < sizeof(in); i++) in[i] = (unsigned char)(i * i >> 7);
    for (unsigned k = 0; k < 4; k++) {
        z_stream s = { 0 }; s.next_in = in; s.avail_in = sizes[k]; s.next_out = z; s.avail_out = sizeof(z);
        assert(!deflateInit2(&s, 9, 8, 31, 8, 0) && deflate(&s, 4) == 1); unsigned zn = (unsigned)s.total_out; deflateEnd(&s);
        unsigned char *g = sp_gunzip(dlsym, RTLD_DEFAULT, z, zn, 4u << 20, &len);
        assert(g && len == sizes[k] && !memcmp(g, in, len)); free(g);
        assert(!sp_gunzip(dlsym, RTLD_DEFAULT, z, zn - 1, 4u << 20, &len));
        assert(!sp_gunzip(dlsym, RTLD_DEFAULT, z, zn + 1, 4u << 20, &len));
        z[zn - 6] ^= 1; assert(!sp_gunzip(dlsym, RTLD_DEFAULT, z, zn, 4u << 20, &len)); z[zn - 6] ^= 1;
        if (k == 3) assert(!sp_gunzip(dlsym, RTLD_DEFAULT, z, zn, 299999, &len));
    }
    puts("softpic ok");
    return 0;
}
