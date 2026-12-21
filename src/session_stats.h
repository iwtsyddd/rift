#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
struct wl_display;
bool rift_stats_init(struct wl_display *,const char *renderer);
int rift_stats_query(void);
#ifdef __cplusplus
}
#endif
