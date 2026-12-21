// Test binary only, never linked into Rift. A headless wlroots backend has no
// DRM render node of its own. Supply one only for an explicitly requested GPU
// fixture run; never touch a card node, DRM master, VT, input device or seat.
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
int __real_wlr_backend_get_drm_fd(struct wlr_backend *);
int __wrap_wlr_backend_get_drm_fd(struct wlr_backend *backend) {
    int fd=__real_wlr_backend_get_drm_fd(backend);
    const char *path=getenv("RIFT_QA_RENDER_NODE");
    if (fd>=0 || !wlr_backend_is_headless(backend) || !path ||
        strncmp(path,"/dev/dri/renderD",16) || strlen(path)!=19 || strspn(path+16,"0123456789")!=3) return fd;
    static int render=-1;
    if (render<0) render=open(path,O_RDWR|O_CLOEXEC|O_NOFOLLOW);
    return render;
}
