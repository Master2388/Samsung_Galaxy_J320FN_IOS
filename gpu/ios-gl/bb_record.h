/* Run 176: what happens to a small, steady change such as the digits of the stopwatch (included by gles_mesa.c).
 * After 60 pictures in a row with at most 12 draws, an upload in every fourth or more, 40 pictures are recorded, at most
 * 3 times; once more after 240 such pictures without uploads (Run 176 wanted one in every picture and never started).  Written to the log afterwards, so that writing does not disturb.  One line per picture:
 *   T/S/I = glTexImage2D, glTexSubImage2D, IOSurface; texture:width x height, check number of the pixels handed over
 *   D = drawn from: texture @ address in the chip, check number of what is in its memory
 *   P = memory of the picture before this one, 16 bands of 80 lines from top to bottom
 * The digits never repeat, so a check number that comes back means old content, and the first place where that happens
 * is where the fault is. */
#define REC_START 60u
#define REC_PICS  40u
#define REC_RUNS  3u
static char rec_buf[40000];
static uint32_t rec_len, rec_on, rec_pics, rec_quiet, rec_with, rec_runs, rec_bare, rec_ups;
static GLuint rec_drawn[8];
static uint32_t rec_ndrawn;
static const uint8_t *rec_prev;

static void rec_put(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void rec_put(const char *fmt, ...)
{
    va_list ap;
    int n;
    if (rec_len >= sizeof(rec_buf) - 1u)
        return;
    va_start(ap, fmt);
    n = vsnprintf(rec_buf + rec_len, sizeof(rec_buf) - rec_len, fmt, ap);
    va_end(ap);
    if (n > 0)
        rec_len = rec_len + (uint32_t)n < sizeof(rec_buf) ? rec_len + (uint32_t)n : (uint32_t)sizeof(rec_buf) - 1u;
}

static uint32_t rec_sum(const volatile uint32_t *p, size_t words, uint32_t step)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < words; i += step)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static void rec_upload(char kind, GLuint tex, uint32_t w, uint32_t h, const void *px, size_t bytes)
{
    if (!is_backboardd_proc())
        return;
    rec_ups++;
    if (!rec_on)
        return;
    rec_put(" %c%u:%ux%u=%08x", kind, tex, w, h,
            px && !((uintptr_t)px & 3u) ? rec_sum((const volatile uint32_t *)px, bytes / 4u, 1u) : 0u);
}

/* before a draw: its textures, except tiny ones and whole screens, once per picture */
static void rec_draw(struct gl_context *ctx)
{
    for (uint32_t u = 0; rec_on && ctx && u < 4u; u++) {
        struct gl_texture_object *t = ctx->Texture.Unit[u].CurrentTex[TEXTURE_2D_INDEX];
        struct lima_resource *r = t && t->pt ? lima_resource(t->pt) : NULL;
        uint32_t k;
        if (!r || !r->bo)
            continue;
        for (k = 0; k < rec_ndrawn && rec_drawn[k] != t->Name; k++) ;
        if (k < rec_ndrawn || rec_ndrawn == 8u || r->base.width0 * r->base.height0 < 4000u || r->base.height0 >= 1280u)
            continue;
        rec_drawn[rec_ndrawn++] = t->Name;
        const uint32_t *m = lima_bo_map(r->bo);
        rec_put(" D%u@%x=%08x", t->Name, r->bo->va, m ? rec_sum(m, r->bo->size / 4u, 7u) : 0u);
    }
}

/* a picture of the screen is ready; memory: 720 x 1280, 2880 bytes a line */
static void rec_picture(uint32_t draws, const uint8_t *memory, uint32_t pa)
{
    if (!rec_on) {
        int start = 0;
        if (!draws || draws > 12u)
            rec_quiet = rec_with = 0;
        else {
            rec_quiet++;
            rec_with += rec_ups != 0;
        }
        rec_ups = 0;
        if (rec_quiet >= REC_START && rec_with * 4u >= rec_quiet && rec_runs < REC_RUNS) {
            rec_runs++;
            start = 1;
        } else if (rec_quiet >= 4u * REC_START && !rec_with && !rec_bare)
            start = rec_bare = 1;
        if (start) {
            rec_on = 1;
            rec_len = rec_pics = rec_ndrawn = 0;
            rec_prev = NULL;
            rec_put("[REC] start, uploads in %u of %u\n[REC] 0", rec_with, rec_quiet);
            rec_quiet = rec_with = 0;
        }
        return;
    }
    rec_put(" ms=%u d=%u pa=%x P=", now_ms(), draws, pa);
    for (uint32_t b = 0; rec_prev && b < 16u; b++) {
        uint32_t h = 0;
        for (uint32_t y = b * 80u; y < b * 80u + 80u; y += 8u)
            h = h * 31u + rec_sum((const volatile uint32_t *)(rec_prev + y * 2880u), 720u, 4u);
        rec_put("%04x%s", (h ^ h >> 16) & 0xffffu, b < 15u ? "," : "");
    }
    rec_prev = memory;
    rec_ndrawn = 0;
    if (++rec_pics < REC_PICS) {
        rec_put("\n[REC] %u", rec_pics);
        return;
    }
    rec_put("\n[REC] end\n");
    rec_on = rec_ups = 0;
    (void)write(2, rec_buf, rec_len);
}
