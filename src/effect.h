#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { RIFT_EFFECT_SIZE = 128, RIFT_EFFECT_GRID = 4, RIFT_EFFECT_CELL = 32,
       RIFT_EFFECT_FRAMES = RIFT_EFFECT_GRID * RIFT_EFFECT_GRID, RIFT_EFFECT_LIMIT = 16384, RIFT_EFFECT_ERROR = 256 };
/* Output is premultiplied DRM_FORMAT_ARGB8888, with the top row first. */
bool rift_effect_is_animated(const char *);
bool rift_effect_bake(const char *, uint32_t *, char error[RIFT_EFFECT_ERROR]);
bool rift_effect_bake_isolated(const char *, uint32_t *, char error[RIFT_EFFECT_ERROR]);
int rift_effect_worker(void);
#ifdef __cplusplus
}
#endif
