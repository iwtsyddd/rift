#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct wlr_output;
struct rift_scroll_stats;
/* The session holds NULL unless RIFT_SCROLL_STATS=1. Never record the events
 * themselves. A local render/commit measurement isn't GPU execution time. */
struct rift_scroll_stats *rift_scroll_stats_create(struct wlr_output *);
void rift_scroll_stats_destroy(struct rift_scroll_stats *);
void rift_scroll_stats_axis(struct rift_scroll_stats *);
uint64_t rift_scroll_stats_begin(struct rift_scroll_stats *);
void rift_scroll_stats_end(struct rift_scroll_stats *, uint64_t start);
#ifdef __cplusplus
}
#endif
