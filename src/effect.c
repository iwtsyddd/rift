#define _GNU_SOURCE
#include "effect.h"
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <string.h>
bool rift_effect_is_animated(const char *source) {
    static const char tag[] = "// rift: flipbook";
    const size_t n = sizeof(tag) - 1;
    return source && strncmp(source, tag, n) == 0 &&
           (source[n] == '\n' || (source[n] == '\r' && source[n + 1] == '\n'));
}
#ifdef RIFT_HAS_EFFECTS
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

static GLuint shader(GLenum kind, GLsizei count, const char **src, char *error) {
    GLuint id = glCreateShader(kind);
    if (!id) { strcpy(error, "cannot create GLSL shader"); return 0; }
    glShaderSource(id, count, src, NULL);
    glCompileShader(id);
    GLint ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        strcpy(error, "GLSL compile failed");
        GLsizei length = 0;
        glGetShaderInfoLog(id, RIFT_EFFECT_ERROR - 1, &length, error);
        if (!length) strcpy(error, "GLSL compile failed");
        glDeleteShader(id);
        return 0;
    }
    return id;
}
static bool bake(const char *source, uint32_t *pixels, char *error) {
    static const char *vert =
        "#version 100\nattribute vec2 pos; varying mediump vec2 uv;\n"
        "void main() { uv = vec2(pos.x + 1.0, 1.0 - pos.y) * 0.5;"
        " gl_Position = vec4(pos, 0.0, 1.0); }\n";
    const bool animated = rift_effect_is_animated(source);
    const char *frag[] = {
        "#version 100\nprecision mediump float; varying mediump vec2 uv;\n",
        animated ? "uniform float rift_phase;\n#line 1\n" : "#line 1\n",
        source,
        "\n#undef main\n#undef clamp\n#undef vec4\n#undef gl_FragColor\n#undef uv\n"
        "void main() { vec4 c = clamp(rift_effect(uv), 0.0, 1.0);"
        " gl_FragColor = vec4(c.rgb * c.a, c.a); }\n",
    };
    GLuint vs = shader(GL_VERTEX_SHADER, 1, &vert, error);
    GLuint fs = vs ? shader(GL_FRAGMENT_SHADER, 4, frag, error) : 0;
    if (!vs || !fs) return false;
    GLuint program = glCreateProgram();
    if (!program) { strcpy(error, "cannot create GLSL program"); return false; }
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "pos");
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLsizei length = 0;
        glGetProgramInfoLog(program, RIFT_EFFECT_ERROR - 1, &length, error);
        if (!length) strcpy(error, "GLSL link failed");
        return false;
    }

    const float tri[] = {-1,-1, 3,-1, -1,3};
    glViewport(0, 0, RIFT_EFFECT_SIZE, RIFT_EFFECT_SIZE);
    glDisable(GL_DITHER);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri);
    glEnableVertexAttribArray(0);
    if (animated) {
        GLint phase = glGetUniformLocation(program, "rift_phase");
        for (int i = 0; i < RIFT_EFFECT_FRAMES; ++i) {
            const int x = (i % RIFT_EFFECT_GRID) * RIFT_EFFECT_CELL;
            const int y = RIFT_EFFECT_SIZE - (1 + i / RIFT_EFFECT_GRID) * RIFT_EFFECT_CELL;
            // Keep a one-texel guard band around each frame.
            glViewport(x + 1, y + 1, RIFT_EFFECT_CELL - 2, RIFT_EFFECT_CELL - 2);
            glUniform1f(phase, (float)i / (RIFT_EFFECT_FRAMES - 1));
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    } else {
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    unsigned char rgba[RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE * 4];
    glReadPixels(0, 0, RIFT_EFFECT_SIZE, RIFT_EFFECT_SIZE, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (glGetError() != GL_NO_ERROR) { strcpy(error, "GLSL bake draw/readback failed"); return false; }
    // glReadPixels starts at the bottom; Rift textures start at the top.
    for (unsigned y = 0; y < RIFT_EFFECT_SIZE; ++y) {
        for (unsigned x = 0; x < RIFT_EFFECT_SIZE; ++x) {
            unsigned sx = x, sy = y;
            if (animated) {
                // Duplicate each frame's outer texels into its guard band,
                // including corners. Bilinear filtering never sees a neighbor.
                sx += (x % RIFT_EFFECT_CELL == 0);
                sx -= (x % RIFT_EFFECT_CELL == RIFT_EFFECT_CELL - 1);
                sy += (y % RIFT_EFFECT_CELL == 0);
                sy -= (y % RIFT_EFFECT_CELL == RIFT_EFFECT_CELL - 1);
            }
            unsigned char *p = &rgba[4 * ((RIFT_EFFECT_SIZE - 1 - sy) * RIFT_EFFECT_SIZE + sx)];
            // Preserve blend invariants even for NaNs in a user's effect.
            unsigned r = p[0] < p[3] ? p[0] : p[3], g = p[1] < p[3] ? p[1] : p[3];
            unsigned b = p[2] < p[3] ? p[2] : p[3];
            pixels[y * RIFT_EFFECT_SIZE + x] = ((uint32_t)p[3] << 24) | (r << 16) | (g << 8) | b;
        }
    }
    return true;
}
#endif

bool rift_effect_bake(const char *source, uint32_t *pixels, char error[RIFT_EFFECT_ERROR]) {
    if (!source || !*source || strnlen(source, RIFT_EFFECT_LIMIT + 1) > RIFT_EFFECT_LIMIT) {
        strcpy(error, "empty or oversized GLSL effect");
        return false;
    }
#ifdef RIFT_HAS_EFFECTS
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay display = platform ? platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, NULL, NULL)) {
        strcpy(error, "cannot initialize surfaceless EGL");
        return false;
    }
    bool ok = false;
    EGLConfig cfg;
    EGLint n;
    EGLContext ctx = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    const EGLint props[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                          EGL_RED_SIZE,8, EGL_GREEN_SIZE,8, EGL_BLUE_SIZE,8, EGL_ALPHA_SIZE,8, EGL_NONE};
    const EGLint pbuffer[] = {EGL_WIDTH,RIFT_EFFECT_SIZE, EGL_HEIGHT,RIFT_EFFECT_SIZE, EGL_NONE};
    const EGLint context[] = {EGL_CONTEXT_CLIENT_VERSION,2, EGL_NONE};
    if (!eglBindAPI(EGL_OPENGL_ES_API) || !eglChooseConfig(display, props, &cfg, 1, &n) || n != 1 ||
        (surface = eglCreatePbufferSurface(display, cfg, pbuffer)) == EGL_NO_SURFACE ||
        (ctx = eglCreateContext(display, cfg, EGL_NO_CONTEXT, context)) == EGL_NO_CONTEXT ||
        !eglMakeCurrent(display, surface, surface, ctx)) {
        strcpy(error, "cannot create EGL shader context");
    } else {
        ok = bake(source, pixels, error);
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext(display, ctx);
    if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
    eglTerminate(display);
    eglReleaseThread();
    return ok;
#else
    (void)pixels;
    strcpy(error, "this Rift build lacks optional EGL/GLES2 shader support");
    return false;
#endif
}

int rift_effect_worker(void) {
    char source[RIFT_EFFECT_LIMIT + 1], error[RIFT_EFFECT_ERROR] = {0};
    uint32_t pixels[RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE];
    const size_t n = fread(source, 1, sizeof(source), stdin);
    if (n == sizeof(source) || ferror(stdin) || memchr(source, 0, n)) return 3;
    source[n] = '\0';
    if (!rift_effect_bake(source, pixels, error)) {
        return fwrite(error, 1, sizeof(error), stdout) == sizeof(error) ? 1 : 3;
    }
    return fwrite(pixels, 1, sizeof(pixels), stdout) == sizeof(pixels) ? 0 : 3;
}

struct rift_effect_job {
    pid_t pid;
    int fd;
    size_t input_size;
    struct timespec begin;
    bool timed_out, cancelled;
};

struct rift_effect_job *rift_effect_job_start(const char *source, char error[RIFT_EFFECT_ERROR]) {
#ifndef RIFT_HAS_EFFECTS
    (void)source;
    strcpy(error, "this Rift build lacks optional EGL/GLES2 shader support");
    return NULL;
#else
    const size_t n = source ? strnlen(source, RIFT_EFFECT_LIMIT + 1) : 0;
    if (!n || n > RIFT_EFFECT_LIMIT) {
        strcpy(error, "empty or oversized GLSL effect");
        return NULL;
    }
    struct rift_effect_job *job = calloc(1, sizeof(*job));
    if (!job) {
        strcpy(error, "cannot allocate GLSL job");
        return NULL;
    }

    // One anonymous file serves stdin and stdout in the helper. Stdout appends
    // the fixed-size result after stdin has consumed the source. No user paths
    // or compositor sockets are passed to the helper.
    int fd = memfd_create("rift-shader", MFD_CLOEXEC);
    if (fd < 0 || write(fd, source, n) != (ssize_t)n || lseek(fd, 0, SEEK_SET) != 0) {
        strcpy(error, "cannot stage GLSL effect source");
        goto fail;
    }
    // Ensure the spawn actions cannot alias a closed stdin/stdout.
    if (fd <= STDERR_FILENO) {
        int copy = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
        close(fd);
        fd = copy;
        if (fd < 0) {
            strcpy(error, "cannot stage GLSL effect source");
            goto fail;
        }
    }
    if (clock_gettime(CLOCK_MONOTONIC, &job->begin) != 0) {
        strcpy(error, "cannot time GLSL worker");
        goto fail;
    }
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if (err) {
        strcpy(error, "cannot initialize GLSL worker");
        goto fail;
    }
    err = posix_spawn_file_actions_adddup2(&actions, fd, STDIN_FILENO);
    if (!err) err = posix_spawn_file_actions_adddup2(&actions, fd, STDOUT_FILENO);
    char *const argv[] = {"rift", "--internal-bake-effect", NULL};
    if (!err) err = posix_spawn(&job->pid, "/proc/self/exe", &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (err) {
        strcpy(error, "cannot spawn GLSL worker");
        goto fail;
    }

    job->fd = fd;
    job->input_size = n;
    return job;
fail:
    if (fd >= 0) close(fd);
    free(job);
    return NULL;
#endif
}

int rift_effect_job_poll(struct rift_effect_job *job, uint32_t *pixels,
                         char error[RIFT_EFFECT_ERROR]) {
    if (!job || job->pid <= 0) {
        strcpy(error, "GLSL worker is not running");
        return -1;
    }
    int status;
    const pid_t child = waitpid(job->pid, &status, WNOHANG);
    if (child == 0 || (child < 0 && errno == EINTR)) {
        struct timespec now;
        if (!job->timed_out && clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
            const double elapsed = (now.tv_sec - job->begin.tv_sec) +
                1e-9 * (now.tv_nsec - job->begin.tv_nsec);
            if (elapsed >= 2.5) {
                job->timed_out = true;
                kill(job->pid, SIGKILL);
            }
        }
        return 0;
    }
    job->pid = 0;
    if (job->cancelled) {
        strcpy(error, "GLSL worker was cancelled");
        return -1;
    }
    if (job->timed_out) {
        strcpy(error, "GLSL worker exceeded its 2.5 second budget");
        return -1;
    }
    const size_t image_bytes = RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE * sizeof(*pixels);
    if (child > 0 && WIFEXITED(status)) {
        if (WEXITSTATUS(status) == 0) {
            // Validate the entire reply before touching the destination.
            uint32_t result[RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE];
            if (pread(job->fd, result, image_bytes, job->input_size) == (ssize_t)image_bytes) {
                memcpy(pixels, result, image_bytes);
                return 1;
            }
        } else if (WEXITSTATUS(status) == 1 &&
                   pread(job->fd, error, RIFT_EFFECT_ERROR, job->input_size) == RIFT_EFFECT_ERROR) {
            error[RIFT_EFFECT_ERROR - 1] = '\0';
            return -1;
        }
    }
    strcpy(error, "GLSL worker failed to return an image");
    return -1;
}

void rift_effect_job_cancel(struct rift_effect_job *job) {
    if (!job || job->pid <= 0 || job->cancelled) return;
    job->cancelled = true;
    kill(job->pid, SIGKILL);
}

void rift_effect_job_destroy(struct rift_effect_job *job) {
    if (!job) return;
    if (job->pid > 0) {
        rift_effect_job_cancel(job);
        while (waitpid(job->pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    close(job->fd);
    free(job);
}

bool rift_effect_bake_isolated(const char *source, uint32_t *pixels, char error[RIFT_EFFECT_ERROR]) {
#ifndef RIFT_HAS_EFFECTS
    return rift_effect_bake(source, pixels, error);
#else
    struct rift_effect_job *job = rift_effect_job_start(source, error);
    if (!job) return false;
    int result;
    while ((result = rift_effect_job_poll(job, pixels, error)) == 0)
        nanosleep(&(struct timespec){.tv_nsec = 10000000}, NULL);
    rift_effect_job_destroy(job);
    return result == 1;
#endif
}
