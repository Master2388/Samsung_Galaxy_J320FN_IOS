/* When must a copied app picture be copied again (gles_mesa.c; tests/tex_fresh_test.c)?
 *
 * Apple's chip reads an IOSurface directly, so QuartzCore links it to a texture only once and later just uses the texture
 * again; after a change it only raises the surface's seed (CA::Render::Image::update_iosurface).  Here the texture is a copy.
 * Until Run 176 nobody looked at the seed then: the digits of the stopwatch fell back to old copies. */
#ifndef J3_TEX_FRESH_H
#define J3_TEX_FRESH_H
#include <stdint.h>
/* Value to keep for a copy.  From IOSurfaceGetSeed, not from IOSurfaceLock: that one only gives back the seed of this
 * program's own last unlock, 0 at first (Runs 175, 176: nothing was ever copied again).  Never 0, which means "no copy". */
static inline uint32_t tex_seed(uint32_t now) { return now ? now : ~0u; }
/* copied: seed of the copy, 0 = the texture holds something else by now; seen, now: IOSurfaceGetSeed before the copy and
 * now; target: the chip draws into this texture itself */
static inline int tex_stale(uint32_t copied, uint32_t seen, uint32_t now, int target)
{
    return copied && !target && seen != now;
}
#endif
