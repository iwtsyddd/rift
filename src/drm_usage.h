#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

struct rift_drm_usage {
    uint64_t id;
    char device[32];
    uint64_t vram_kib;
    bool has_vram;
};
bool rift_drm_usage_parse(FILE *,struct rift_drm_usage *);
bool rift_drm_usage_sum(const struct rift_drm_usage *,size_t,uint64_t *);
bool rift_drm_vram_self(uint64_t *);
