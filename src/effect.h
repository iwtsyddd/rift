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
/* A job owns one bounded external GLSL worker. Start/poll do not wait for
 * shader compilation. On terminal poll the job must still be destroyed. */
struct rift_effect_job;
struct rift_effect_job *rift_effect_job_start(const char *, char error[RIFT_EFFECT_ERROR]);
/* -1 failed, 0 running, 1 baked; pixels are untouched on failure. */
int rift_effect_job_poll(struct rift_effect_job *, uint32_t *, char error[RIFT_EFFECT_ERROR]);
void rift_effect_job_cancel(struct rift_effect_job *); // request termination without waiting
void rift_effect_job_destroy(struct rift_effect_job *);
bool rift_effect_bake_isolated(const char *, uint32_t *, char error[RIFT_EFFECT_ERROR]);
int rift_effect_worker(void);
#ifdef __cplusplus
}
#endif
