#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <pixman.h>

enum { RIFT_CORNER_RADIUS = 16, RIFT_COVERAGE_STEPS = 16 };
struct rift_fringe {
    unsigned outer, ring;
    pixman_region32_t clip;
};
struct rift_outline {
    pixman_region32_t core; // fully covered tile pixels, including under the ring
    pixman_region32_t ring[RIFT_COVERAGE_STEPS + 1]; // disjoint coverage buckets
    struct rift_fringe *fringe;
    size_t count, capacity;
};
void rift_outline_init(struct rift_outline *);
void rift_outline_fini(struct rift_outline *);
bool rift_outline_build(struct rift_outline *, int x, int y, int w, int h, int r, int width);
float rift_outline_content_alpha(unsigned outer, unsigned ring, float border_alpha);
