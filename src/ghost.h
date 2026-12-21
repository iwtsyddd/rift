#pragma once
#include "output.h"
#ifdef __cplusplus
extern "C" {
#endif
// An opt-in reference to the last presented root client buffer. No client
// surface, input node, live callbacks, popups or C++ Window survives closing.
struct rift_ghost;
void rift_ghost_enable(struct rift_window_scene *, bool);
struct rift_ghost *rift_ghost_begin(struct rift_window_scene *);
void rift_ghost_pose(struct rift_ghost *, double scale, double dx, double dy, double opacity);
void rift_ghost_end(struct rift_ghost *);
#ifdef __cplusplus
}
#endif
