#define _GNU_SOURCE
#include "wl.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

// Wayland's interface descriptions start with their name; nothing else is read here.
typedef struct {
    const char* name;
} WlIface;
typedef struct wl_proxy wl_proxy;
typedef struct wl_display wl_display;

// Request opcodes, in the order of the protocol XML.
enum {
    kDisplayGetRegistry = 1,
    kRegistryBind = 0,
    kCompositorCreateSurface = 0,
    kShmCreatePool = 0,
    kPoolCreateBuffer = 0,
    kPoolDestroy = 1,
    kBufferDestroy = 0,
    kSurfaceDestroy = 0,
    kSurfaceAttach = 1,
    kSurfaceDamage = 2,
    kSurfaceCommit = 6,
    kIviApplicationSurfaceCreate = 0,
    kIviSurfaceDestroy = 0,
    kShmFormatArgb8888 = 0,
};

#define MAX_W 1280
#define MAX_H 480

struct BcWayland {
    void *lib, *ivi;
    wl_display* (*connect)(const char*);
    void (*disconnect)(wl_display*);
    int (*roundtrip)(wl_display*);
    int (*dispatch)(wl_display*);
    int (*dispatchPending)(wl_display*);
    int (*flush)(wl_display*);
    int (*getFd)(wl_display*);
    void (*marshal)(wl_proxy*, uint32_t, ...);
    wl_proxy* (*construct)(wl_proxy*, uint32_t, const WlIface*, ...);
    int (*addListener)(wl_proxy*, void (**)(void), void*);
    void (*destroy)(wl_proxy*);
    const WlIface *registryI, *compositorI, *surfaceI, *shmI, *poolI, *bufferI, *iviAppI, *iviSurfaceI;

    wl_display* display;
    wl_proxy *registry, *compositor, *shm, *iviApp, *surface, *iviSurface, *pool;
    wl_proxy* buffer[2];
    int busy[2], last, w, h;
    double heldSince;  // when a frame first found both buffers held, 0 if not
    uint32_t* pixels;  // MAX_W * MAX_H * 2 pixels: two buffers at most that size
    size_t mapped;
};

static int sym(void* lib, const char* name, void* out) {
    void* p = dlsym(lib, name);
    memcpy(out, &p, sizeof(p));
    return p != NULL;
}

static void onGlobal(void* data, wl_proxy* reg, uint32_t name, const char* iface, uint32_t version) {
    BcWayland* wl = data;
    (void)version;
    if (!iface) return;
    const WlIface* want = NULL;
    wl_proxy** slot = NULL;
    if (!strcmp(iface, "wl_compositor")) want = wl->compositorI, slot = &wl->compositor;
    else if (!strcmp(iface, "wl_shm")) want = wl->shmI, slot = &wl->shm;
    else if (!strcmp(iface, "ivi_application")) want = wl->iviAppI, slot = &wl->iviApp;
    if (slot && !*slot) *slot = wl->construct(reg, kRegistryBind, want, name, want->name, 1u, NULL);
}
static void onGlobalRemove(void* data, wl_proxy* reg, uint32_t name) {
    (void)data, (void)reg, (void)name;
}
static void onRelease(void* data, wl_proxy* buffer) {
    BcWayland* wl = data;
    for (int i = 0; i < 2; ++i)
        if (wl->buffer[i] == buffer) wl->busy[i] = 0;
}

static int load(BcWayland* wl) {
    wl->lib = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
    wl->ivi = dlopen("libivi-application.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!wl->lib || !wl->ivi) {
        fprintf(stderr, "bordcomputer: Wayland library missing (%s)\n", dlerror());
        return 0;
    }
    return sym(wl->lib, "wl_display_connect", &wl->connect) && sym(wl->lib, "wl_display_disconnect", &wl->disconnect) &&
           sym(wl->lib, "wl_display_roundtrip", &wl->roundtrip) && sym(wl->lib, "wl_display_dispatch", &wl->dispatch) &&
           sym(wl->lib, "wl_display_dispatch_pending", &wl->dispatchPending) &&
           sym(wl->lib, "wl_display_flush", &wl->flush) && sym(wl->lib, "wl_display_get_fd", &wl->getFd) &&
           sym(wl->lib, "wl_proxy_marshal", &wl->marshal) &&
           sym(wl->lib, "wl_proxy_marshal_constructor", &wl->construct) &&
           sym(wl->lib, "wl_proxy_add_listener", &wl->addListener) && sym(wl->lib, "wl_proxy_destroy", &wl->destroy) &&
           sym(wl->lib, "wl_registry_interface", &wl->registryI) &&
           sym(wl->lib, "wl_compositor_interface", &wl->compositorI) &&
           sym(wl->lib, "wl_surface_interface", &wl->surfaceI) && sym(wl->lib, "wl_shm_interface", &wl->shmI) &&
           sym(wl->lib, "wl_shm_pool_interface", &wl->poolI) && sym(wl->lib, "wl_buffer_interface", &wl->bufferI) &&
           sym(wl->ivi, "ivi_application_interface", &wl->iviAppI) &&
           sym(wl->ivi, "ivi_surface_interface", &wl->iviSurfaceI);
}

// One shared-memory pool for two buffers of the largest size, allocated up front so a full tmpfs never raises SIGBUS
// while drawing.
static int makePool(BcWayland* wl) {
    wl->mapped = (size_t)MAX_W * MAX_H * 4 * 2;
    const char* dir = getenv("XDG_RUNTIME_DIR");
    char path[256];
    snprintf(path, sizeof(path), "%s/bordcomputer-XXXXXX", dir && *dir ? dir : "/tmp");
    int fd = mkstemp(path);
    if (fd < 0) return 0;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    unlink(path);
    int ok = posix_fallocate(fd, 0, (off_t)wl->mapped) == 0;
    if (!ok && ftruncate(fd, (off_t)wl->mapped) == 0) {
        static const char zero[4096];
        ok = 1;
        for (size_t left = wl->mapped; ok && left > 0;) {
            const ssize_t n = write(fd, zero, left < sizeof(zero) ? left : sizeof(zero));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) ok = 0;
            else left -= (size_t)n;
        }
    }
    void* p = ok ? mmap(NULL, wl->mapped, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (p == MAP_FAILED) {
        close(fd);
        return 0;
    }
    wl->pixels = p;
    wl->pool = wl->construct(wl->shm, kShmCreatePool, wl->poolI, NULL, fd, (int32_t)wl->mapped);
    close(fd);  // the request carried its own copy
    return wl->pool != NULL;
}

static void dropBuffers(BcWayland* wl) {
    for (int i = 0; i < 2; ++i) {
        if (wl->buffer[i]) {
            wl->marshal(wl->buffer[i], kBufferDestroy);
            wl->destroy(wl->buffer[i]);
            wl->buffer[i] = NULL;
        }
        wl->busy[i] = 0;
    }
    wl->w = wl->h = 0;
}

static int makeBuffers(BcWayland* wl, int w, int h) {
    static void (*const listener[1])(void) = {(void (*)(void))onRelease};
    dropBuffers(wl);
    for (int i = 0; i < 2; ++i) {
        wl->buffer[i] = wl->construct(wl->pool, kPoolCreateBuffer, wl->bufferI, NULL,
                                      (int32_t)((size_t)MAX_W * MAX_H * 4 * i), w, h, w * 4, kShmFormatArgb8888);
        if (!wl->buffer[i] || wl->addListener(wl->buffer[i], (void (**)(void))listener, wl) != 0) return 0;
    }
    wl->w = w, wl->h = h;
    return 1;
}

BcWayland* bc_wl_open(uint32_t surfaceId) {
    BcWayland* wl = calloc(1, sizeof(*wl));
    if (!wl) return NULL;
    if (!load(wl)) {
        bc_wl_close(wl);
        return NULL;
    }
    wl->display = wl->connect(NULL);
    if (!wl->display) {
        fprintf(stderr, "bordcomputer: the compositor refused the connection\n");
        bc_wl_close(wl);
        return NULL;
    }
    static void (*const registryListener[2])(void) = {(void (*)(void))onGlobal, (void (*)(void))onGlobalRemove};
    wl->registry = wl->construct((wl_proxy*)wl->display, kDisplayGetRegistry, wl->registryI, NULL);
    if (!wl->registry || wl->addListener(wl->registry, (void (**)(void))registryListener, wl) != 0 ||
        wl->roundtrip(wl->display) < 0 || wl->roundtrip(wl->display) < 0 || !wl->compositor || !wl->shm ||
        !wl->iviApp) {
        fprintf(stderr, "bordcomputer: compositor without wl_compositor, wl_shm or ivi_application\n");
        bc_wl_close(wl);
        return NULL;
    }
    wl->surface = wl->construct(wl->compositor, kCompositorCreateSurface, wl->surfaceI, NULL);
    wl->iviSurface =
        wl->surface ? wl->construct(wl->iviApp, kIviApplicationSurfaceCreate, wl->iviSurfaceI, surfaceId, wl->surface,
                                    NULL)
                    : NULL;
    if (!wl->iviSurface || !makePool(wl) || wl->roundtrip(wl->display) < 0) {
        fprintf(stderr, "bordcomputer: surface 0x%x refused (id taken?)\n", surfaceId);
        bc_wl_close(wl);
        return NULL;
    }
    return wl;
}

uint32_t* bc_wl_begin(BcWayland* wl, int w, int h) {
    if (w <= 0 || h <= 0 || w > MAX_W || h > MAX_H) return NULL;
    if ((w != wl->w || h != wl->h) && !makeBuffers(wl, w, h)) return NULL;
    // Never draw into a buffer the compositor still reads: that shows half a frame. With both held, skip this frame
    // (a release is on its way); a compositor that keeps them for a second gets the older one drawn again.
    int i = 1 - wl->last;
    if (wl->busy[i] && !wl->busy[wl->last]) i = wl->last;
    if (wl->busy[i]) {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        const double now = t.tv_sec + t.tv_nsec / 1e9;
        if (wl->heldSince == 0) wl->heldSince = now;
        if (now - wl->heldSince < 1) return NULL;
        i = 1 - wl->last;
    }
    wl->heldSince = 0;
    wl->last = i;
    return wl->pixels + (size_t)MAX_W * MAX_H * wl->last;
}

void bc_wl_commit(BcWayland* wl) {
    const int i = wl->last;
    wl->marshal(wl->surface, kSurfaceAttach, wl->buffer[i], 0, 0);
    wl->marshal(wl->surface, kSurfaceDamage, 0, 0, wl->w, wl->h);
    wl->marshal(wl->surface, kSurfaceCommit);
    wl->busy[i] = 1;
    wl->flush(wl->display);
}

int bc_wl_dispatch(BcWayland* wl) {
    struct pollfd p = {wl->getFd(wl->display), POLLIN, 0};
    if (poll(&p, 1, 0) > 0) {
        if (p.revents & (POLLERR | POLLHUP)) return 0;
        if (wl->dispatch(wl->display) < 0) return 0;  // readable: reads once, never blocks
    }
    return wl->dispatchPending(wl->display) >= 0 && wl->flush(wl->display) >= 0;
}

int bc_wl_fd(BcWayland* wl) {
    return wl->getFd(wl->display);
}

void bc_wl_close(BcWayland* wl) {
    if (!wl) return;
    if (wl->display) {
        dropBuffers(wl);
        if (wl->pool) wl->marshal(wl->pool, kPoolDestroy), wl->destroy(wl->pool);
        if (wl->iviSurface) wl->marshal(wl->iviSurface, kIviSurfaceDestroy), wl->destroy(wl->iviSurface);
        if (wl->surface) wl->marshal(wl->surface, kSurfaceDestroy), wl->destroy(wl->surface);
        wl_proxy* proxies[] = {wl->iviApp, wl->shm, wl->compositor, wl->registry};
        for (size_t i = 0; i < sizeof(proxies) / sizeof(proxies[0]); ++i)
            if (proxies[i]) wl->destroy(proxies[i]);
        wl->flush(wl->display);
        wl->disconnect(wl->display);
    }
    if (wl->pixels) munmap(wl->pixels, wl->mapped);
    if (wl->ivi) dlclose(wl->ivi);
    if (wl->lib) dlclose(wl->lib);
    free(wl);
}
