#include "outline.h"
#include <stdlib.h>

// Squared distances in eighth-pixel samples, measured from the corner.
static unsigned quarter(int r, int x, int y) {
    if (r <= 0 || x >= r || y >= r) return RIFT_COVERAGE_STEPS;
    int dx = r - x, dy = r - y;
    if (dx*dx + dy*dy <= r*r) return RIFT_COVERAGE_STEPS;
    if ((dx-1)*(dx-1) + (dy-1)*(dy-1) >= r*r) return 0;
    unsigned n = 0;
    for (int sy = 1; sy < 16; sy += 2)
        for (int sx = 1; sx < 16; sx += 2) {
            int u = 16*dx - sx, v = 16*dy - sy;
            n += u*u + v*v <= 256*r*r;
        }
    return (n + 2) / 4;
}

void rift_outline_init(struct rift_outline *a) {
    *a = (struct rift_outline){0};
    pixman_region32_init(&a->core);
    for (unsigned i = 1; i <= RIFT_COVERAGE_STEPS; ++i) pixman_region32_init(&a->ring[i]);
}
void rift_outline_fini(struct rift_outline *a) {
    pixman_region32_fini(&a->core);
    for (unsigned i = 1; i <= RIFT_COVERAGE_STEPS; ++i) pixman_region32_fini(&a->ring[i]);
    for (size_t i = 0; i < a->count; ++i) pixman_region32_fini(&a->fringe[i].clip);
    free(a->fringe);
}

static void add(pixman_region32_t *p, int x, int y, int w, int h) {
    if (w > 0 && h > 0) pixman_region32_union_rect(p, p, x, y, w, h);
}

static pixman_region32_t *fringe(struct rift_outline *a, unsigned outer, unsigned ring) {
    for (size_t i = 0; i < a->count; ++i)
        if (a->fringe[i].outer == outer && a->fringe[i].ring == ring)
            return &a->fringe[i].clip;
    if (a->count == a->capacity) {
        size_t next = a->capacity ? a->capacity * 2 : 16;
        void *p = realloc(a->fringe, next * sizeof(*a->fringe));
        if (!p) return NULL;
        a->fringe = p;
        a->capacity = next;
    }
    struct rift_fringe *f = &a->fringe[a->count++];
    f->outer = outer;
    f->ring = ring;
    pixman_region32_init(&f->clip);
    return &f->clip;
}

// Consecutive pixels with the same two coverages form a single span. The
// mirrored spans have identical 8x8 subsamples; don't union each pixel into
// a Pixman region separately on every animated resize.
static unsigned coverage(int r, int d, int x, int y) {
    unsigned outer = quarter(r, x, y);
    unsigned inner = d == 0 ? outer : x < d || y < d ? 0 : quarter(r-d, x-d, y-d);
    return outer * (RIFT_COVERAGE_STEPS+1) + (outer-inner);
}

bool rift_outline_build(struct rift_outline *a, int x, int y, int w, int h, int r, int d) {
    pixman_region32_clear(&a->core);
    for (unsigned i = 1; i <= RIFT_COVERAGE_STEPS; ++i) pixman_region32_clear(&a->ring[i]);
    for (size_t i = 0; i < a->count; ++i) pixman_region32_fini(&a->fringe[i].clip);
    a->count = 0;
    if (w <= 0 || h <= 0) return true;
    if (w/2 < r) r = w/2;
    if (h/2 < r) r = h/2;

    // Integer-aligned straight edges are untouched. Only four radius-sized
    // corners need subsampling, even on a large window.
    add(&a->core, x+r, y, w-2*r, h);
    add(&a->core, x, y+r, r, h-2*r);
    add(&a->core, x+w-r, y+r, r, h-2*r);
    pixman_region32_t *solid = &a->ring[RIFT_COVERAGE_STEPS];
    if (d > 0) {
        pixman_region32_copy(solid, &a->core);
        if (w > 2*d && h > 2*d) {
            pixman_region32_t interior;
            pixman_region32_init_rect(&interior, x+d, y+d, w-2*d, h-2*d);
            pixman_region32_subtract(solid, solid, &interior);
            pixman_region32_fini(&interior);
        }
    }
    for (int j = 0; j < r; ++j) {
        int begin = 0;
        unsigned prev = coverage(r, d, 0, j);
        for (int i = 1; i <= r; ++i) {
            unsigned next = i < r ? coverage(r, d, i, j) : 0;
            if (prev == next) continue;
            unsigned outer = prev / (RIFT_COVERAGE_STEPS+1), ring = prev % (RIFT_COVERAGE_STEPS+1);
            if (outer) {
                pixman_region32_t *content = outer == RIFT_COVERAGE_STEPS ? &a->core : fringe(a, outer, ring);
                if (!content) return false;
                int px[] = { x+begin, x+w-i }, py[] = { y+j, y+h-1-j };
                for (int cy = 0; cy < 2; ++cy) for (int cx = 0; cx < 2; ++cx) {
                    add(content, px[cx], py[cy], i-begin, 1);
                    if (ring) add(&a->ring[ring], px[cx], py[cy], i-begin, 1);
                }
            }
            begin = i;
            prev = next;
        }
    }
    return true;
}

float rift_outline_content_alpha(unsigned outer, unsigned ring, float border_alpha) {
    // The border is drawn over content. Compensate its coverage so the
    // backdrop's share is 1-outer rather than attenuating it twice.
    const float border = ring * border_alpha / RIFT_COVERAGE_STEPS;
    return (outer / (float)RIFT_COVERAGE_STEPS - border) / (1.f - border);
}
