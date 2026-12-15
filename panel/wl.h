// A minimal Wayland client for one IVI surface with shared-memory buffers. libwayland-client.so.0 and
// libivi-application.so.0 are loaded at run time. Requests are marshalled by hand with wl_proxy_marshal and
// wl_proxy_marshal_constructor: the car's library predates wl_proxy_marshal_flags, which current headers generate.
#ifndef BC_WL_H
#define BC_WL_H

#include <stdint.h>

typedef struct BcWayland BcWayland;

// Connects, binds wl_compositor, wl_shm and ivi_application and creates the IVI surface with that id.
// NULL on any refusal (the reason goes to stderr).
BcWayland* bc_wl_open(uint32_t surfaceId);
// Pixels (premultiplied ARGB8888, stride w * 4) for the next frame at w x h; reallocates on a size change.
// NULL when no buffer could be made.
uint32_t* bc_wl_begin(BcWayland* wl, int w, int h);
// Shows the frame drawn since bc_wl_begin.
void bc_wl_commit(BcWayland* wl);
// Reads events (buffer releases) without blocking. Returns 0 when the connection broke.
int bc_wl_dispatch(BcWayland* wl);
int bc_wl_fd(BcWayland* wl);
void bc_wl_close(BcWayland* wl);

#endif
