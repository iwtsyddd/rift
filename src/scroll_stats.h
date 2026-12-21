#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
struct wlr_output;
struct rift_scroll_stats;
/* The session holds NULL unless scroll statistics or the detailed trace is enabled. Never record the events
 * themselves. A local render/commit measurement isn't GPU execution time. */
struct wl_event_loop;
struct wlr_buffer;
struct rift_scroll_stats *rift_scroll_stats_create(struct wlr_output *, struct wl_event_loop *);
void rift_trace_fence(struct rift_scroll_stats *, struct wlr_buffer *, uint32_t seq);
enum rift_trace_event { RIFT_T_AXIS, RIFT_T_REQUEST, RIFT_T_FRAME, RIFT_T_CONTENT,
    RIFT_T_PAINT, RIFT_T_SUBMIT, RIFT_T_ANIMATION, RIFT_T_CALLBACKS, RIFT_T_PRESENT,
    RIFT_T_DISCARD, RIFT_T_GPU_DURATION, RIFT_T_NEEDS, RIFT_T_FENCE };
bool rift_trace_enabled(const struct rift_scroll_stats *);
void rift_trace(struct rift_scroll_stats *, enum rift_trace_event, uint32_t seq, uint64_t a, uint64_t b, uint64_t c);
struct wlr_renderer;
struct wlr_render_timer;
struct wlr_render_timer *rift_trace_timer(struct rift_scroll_stats *, struct wlr_renderer *, uint32_t seq);
void rift_scroll_stats_destroy(struct rift_scroll_stats *);
void rift_scroll_stats_axis(struct rift_scroll_stats *);
uint64_t rift_scroll_stats_begin(struct rift_scroll_stats *);
void rift_scroll_stats_end(struct rift_scroll_stats *, uint64_t start);
#ifdef __cplusplus
}
#endif
