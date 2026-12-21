#include "outline.h"
#include <assert.h>
#include <math.h>

static unsigned reference(int w, int h, int r, int x, int y) {
    if (x < 0 || y < 0 || x >= w || y >= h) return 0;
    unsigned hits = 0;
    for (int sy = 0; sy < 8; ++sy) for (int sx = 0; sx < 8; ++sx) {
        double px = x + (sx + .5)/8, py = y + (sy + .5)/8;
        double dx = fmax(0, fmax(r-px, px-(w-r)));
        double dy = fmax(0, fmax(r-py, py-(h-r)));
        hits += dx*dx + dy*dy <= r*r;
    }
    return (hits + 2) / 4;
}

static void test(int w, int h, int r, int d) {
    struct rift_outline a;
    rift_outline_init(&a);
    if (w/2 < r) r = w/2;
    if (h/2 < r) r = h/2;
    // Build twice, including a move with negative coordinates.
    for (int ox = 8; ox >= -8; ox -= 16) {
        assert(rift_outline_build(&a, ox, 9, w, h, r, d));
        int partial = 0, ring_partial = 0;
        for (int y = -1; y <= h; ++y) for (int x = -1; x <= w; ++x) {
            unsigned outer = reference(w,h,r,x,y);
            unsigned inner = reference(w-2*d,h-2*d,r > d ? r-d : 0,x-d,y-d);
            unsigned ring = outer - inner;
            assert(pixman_region32_contains_point(&a.core,x+ox,y+9,NULL) == (outer == 16));
            unsigned groups = 0;
            for (size_t i = 0; i < a.count; ++i) if (
                    pixman_region32_contains_point(&a.fringe[i].clip,x+ox,y+9,NULL)) {
                assert(a.fringe[i].outer == outer && a.fringe[i].ring == ring);
                groups++;
            }
            assert(groups == (outer > 0 && outer < 16));
            for (unsigned i = 1; i <= 16; ++i)
                assert(pixman_region32_contains_point(&a.ring[i],x+ox,y+9,NULL) == (ring == i));
            partial += groups;
            ring_partial += ring > 0 && ring < 16;
            if (outer > 0 && outer < 16) for (unsigned i = 0; i <= 4; ++i) {
                float a = i / 4.f, b = ring / 16.f * a;
                float content = rift_outline_content_alpha(outer,ring,a);
                assert(content >= 0 && content <= 1);
                assert(fabsf(b + content*(1-b) - outer/16.f) < 1e-6f);
            }
        }
        if (r >= 12) assert(partial > 0 && (!d || ring_partial > 0));
        if (r == 0) assert(!partial && !ring_partial);
    }
    rift_outline_fini(&a);
}

int main(void) {
    for (int d = 0; d <= 8; ++d) {
        test(77, 42, 16, d);
        test(9, 15, 16, d);
        test(32, 32, 16, d);
        test(33, 33, 16, d);
        test(1, 17, 16, d);
        test(35, 29, 0, d);
    }
    test(0, 5, 16, 2);
    return 0;
}
