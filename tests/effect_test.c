#include "effect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "effect check failed at %d: %s (%s)\n", __LINE__, #test, error); return 1; } } while (0)
int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--internal-bake-effect") == 0) {
        if (getenv("RIFT_TEST_STALL")) sleep(10);
        return rift_effect_worker();
    }
    uint32_t pixels[RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE];
    char error[RIFT_EFFECT_ERROR] = {0};
    // Distinct colors in three quadrants detect flips, swizzles and alpha.
    const char *shader = "vec4 rift_effect(vec2 p) { return vec4("
        "p.y < 0.5 ? 1.0 : 0.0, p.x > 0.5 ? 1.0 : 0.0, 0.0, 0.5); }";
    const bool ok = rift_effect_bake_isolated(shader, pixels, error);
    if (!ok && (strncmp(error, "cannot initialize surfaceless EGL", 33) == 0 ||
                strncmp(error, "cannot create EGL shader context", 32) == 0)) {
        fprintf(stderr, "GLSL worker pixel test skipped: %s\n", error);
        return 77;
    }
    CHECK(ok);
    // GLES weight 0.5 lands between two UNORM8 values. Drivers round
    // either way; still require consistent alpha and exact premultiplication.
    const uint32_t alpha = pixels[0] >> 24;
    CHECK(alpha == 127u || alpha == 128u);
    const uint32_t a8 = alpha << 24, red = alpha << 16, green = alpha << 8;
    CHECK(pixels[0] == (a8 | red));
    CHECK(pixels[RIFT_EFFECT_SIZE - 1] == (a8 | red | green));
    CHECK(pixels[RIFT_EFFECT_SIZE * (RIFT_EFFECT_SIZE - 1)] == a8);
    CHECK(pixels[RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE - 1] == (a8 | green));
    CHECK(!rift_effect_bake_isolated("vec4 rift_effect(vec2 p) { return nope; }", pixels, error));
    CHECK(strstr(error, "nope") != NULL);
    CHECK(pixels[0] == (a8 | red));
    CHECK(!rift_effect_is_animated(shader));
    CHECK(!rift_effect_is_animated("// rift: flipbookish\n"));
    CHECK(rift_effect_is_animated("// rift: flipbook\r\n"));
    const char *flipbook = "// rift: flipbook\n"
        "vec4 rift_effect(vec2 p) { return vec4(rift_phase,"
        "p.y < 0.5 ? 1.0 : 0.0, p.x > 0.5 ? 1.0 : 0.0, 1.0); }";
    CHECK(rift_effect_bake_isolated(flipbook, pixels, error));
    for (unsigned i = 0; i < RIFT_EFFECT_FRAMES; ++i) {
        const unsigned ox = i % RIFT_EFFECT_GRID * RIFT_EFFECT_CELL;
        const unsigned oy = i / RIFT_EFFECT_GRID * RIFT_EFFECT_CELL;
        for (unsigned y = 0; y < RIFT_EFFECT_CELL; ++y) {
            for (unsigned x = 0; x < RIFT_EFFECT_CELL; ++x) {
                uint32_t expected = 0xff000000u | ((17 * i) << 16);
                if (y < RIFT_EFFECT_CELL / 2) expected |= 0x0000ff00u;
                if (x >= RIFT_EFFECT_CELL / 2) expected |= 0x000000ffu;
                CHECK(pixels[(oy + y) * RIFT_EFFECT_SIZE + ox + x] == expected);
            }
        }
    }
    const uint32_t prior = pixels[0];
    CHECK(setenv("RIFT_TEST_STALL", "1", 1) == 0);
    struct rift_effect_job *job = rift_effect_job_start(shader, error);
    CHECK(job != NULL);
    const int pending = rift_effect_job_poll(job, pixels, error);
    rift_effect_job_cancel(job);
    int cancelled = 0;
    for (unsigned i = 0; i < 1000 && cancelled == 0; ++i) {
        cancelled = rift_effect_job_poll(job, pixels, error);
        if (!cancelled) usleep(1000);
    }
    rift_effect_job_destroy(job);
    CHECK(pending == 0 && cancelled < 0 && pixels[0] == prior);
    CHECK(strstr(error, "cancelled") != NULL);
    CHECK(unsetenv("RIFT_TEST_STALL") == 0);
    CHECK(rift_effect_bake_isolated(shader, pixels, error));
    CHECK(pixels[0] == (a8 | red));
    CHECK(!rift_effect_bake_isolated("", pixels, error));
    CHECK(setenv("RIFT_TEST_STALL", "1", 1) == 0);
    CHECK(!rift_effect_bake_isolated(shader, pixels, error));
    CHECK(strstr(error, "2.5 second budget") != NULL);
    puts("GLSL worker validated: orientation, premultiplication, atlas frames and gutters, invalid source, asynchronous cancellation and timeout");
    return 0;
}
