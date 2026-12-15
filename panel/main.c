// bordcomputer-panel: draws the on-board computer next to the iDrive list, or as the full-screen live view.
//
// The iDrive plugin starts it and writes one command per line to its standard input:
//   cds <property> <json>    a Car Data Service value
//   lang <text>              the iDrive language (vehicle.language)
//   show panel <page>        the panel beside the list, page 0..3
//   trip <odometer> <secs>   the trip as the plugin counts it: odometer at its start, seconds since
//   show full                the live view
//   hide                     nothing on screen
//   demo <0|1|2>             off, electric or combustion demo values
//   brand <mini|bmw|bmwi|bmwm>  the design the HMI runs: on a MINI the colours follow the driving mode
//   world <auto|lounge|gokart>  the colour world chosen in the app
// End of input (the plugin or the HMI stopped) takes the surface away and ends the program.
// Every first value of a property is written once to <data dir>/cds-samples.txt, so the texts a car really sends can
// be checked.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "draw.h"
#include "ilm.h"
#include "wl.h"

enum { HIDDEN, PANEL, FULL };

static double monotonic(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static cairo_font_face_t* load_font(FT_Library lib, const char* const* paths) {
    for (; *paths; ++paths) {
        FT_Face face;
        if (access(*paths, R_OK) == 0 && FT_New_Face(lib, *paths, 0, &face) == 0)
            return cairo_ft_font_face_create_for_ft_face(face, 0);
    }
    return NULL;
}

// The car's own fonts: the MINI type, BMW's, then any.
static int load_fonts(BcFonts* f) {
    static const char* const regular[] = {"/opt/hmi/data/ro/mini/font/MINI_TA_RG.ttf",
                                          "/opt/hmi/data/ro/common/font/BMWTARG.ttf",
                                          "/etc/Browser/font/BMWTARG_3_000.ttf", "/etc/Browser/font/Arial.ttf", NULL};
    static const char* const bold[] = {"/opt/hmi/data/ro/mini/font/MINI_TA_HD.ttf",
                                       "/opt/hmi/data/ro/common/font/BMWTALG.ttf",
                                       "/etc/Browser/font/BMWTABDCN_3_000.ttf", "/etc/Browser/font/Arial.ttf", NULL};
    FT_Library lib;
    if (FT_Init_FreeType(&lib)) return 0;
    f->regular = load_font(lib, regular);
    f->bold = load_font(lib, bold);
    if (!f->bold) f->bold = f->regular;
    return f->regular != NULL;
}

// ---- the first text of every property, for checking the formats on a car --------------------------------------------
static char g_samples[256];
static char g_seen[48][48];
static int g_seenCount;

static void sample(const char* property, const char* json) {
    if (!*g_samples || g_seenCount >= 48) return;
    for (int i = 0; i < g_seenCount; ++i)
        if (!strcmp(g_seen[i], property)) return;
    snprintf(g_seen[g_seenCount++], sizeof(g_seen[0]), "%s", property);
    FILE* f = fopen(g_samples, "a");
    if (!f) return;
    fprintf(f, "%s %.400s\n", property, json);
    fclose(f);
}

// ---- state ----------------------------------------------------------------------------------------------------------
typedef struct {
    BcModel model;
    BcFonts fonts;
    BcWayland* wl;
    int mode, page, placedMode, demo;
    double nextOpen;  // when to try the compositor again after a refusal
    double lastFrame;
} Panel;

static void command(Panel* p, char* line, double now) {
    if (!strncmp(line, "cds ", 4)) {
        char* prop = line + 4;
        char* json = strchr(prop, ' ');
        if (!json) return;
        *json++ = 0;
        if (!strcmp(prop, "vehicle.language")) bc_model_language(&p->model, json);
        sample(prop, json);
        if (!p->demo) bc_model_cds(&p->model, prop, json, now);
    } else if (!strncmp(line, "trip ", 5)) {
        // The plugin's trip, which began before this program: odometer at the start, seconds since.
        double odo, ago;
        if (!p->demo && sscanf(line + 5, "%lf %lf", &odo, &ago) == 2 && odo >= 0 && ago >= 0) {
            p->model.startOdo = odo;
            p->model.started = now - ago;
        }
    } else if (!strncmp(line, "lang ", 5)) {
        bc_model_language(&p->model, line + 5);
    } else if (!strncmp(line, "show panel", 10)) {
        p->mode = PANEL;
        const int page = atoi(line + 10);
        p->page = page >= 0 && page < PAGE_COUNT ? page : 0;
    } else if (!strcmp(line, "show full")) {
        p->mode = FULL;
    } else if (!strcmp(line, "hide")) {
        p->mode = HIDDEN;
    } else if (!strncmp(line, "demo ", 5)) {
        p->demo = atoi(line + 5);
        bc_model_reset(&p->model);  // demo and real values never mix
    } else if (!strncmp(line, "brand ", 6)) {
        p->model.brand = bc_brand_from_name(line + 6);
    } else if (!strncmp(line, "world ", 6)) {
        p->model.world = bc_world_from_name(line + 6);
    }
}

// Draws one frame; 0 when no buffer is free yet.
static int render(Panel* p, double now) {
    const int full = p->mode == FULL;
    const int w = full ? BC_FULL_W : BC_PANEL_W, h = full ? BC_FULL_H : BC_PANEL_H;
    uint32_t* px = bc_wl_begin(p->wl, w, h);
    if (!px) return 0;
    cairo_surface_t* s = cairo_image_surface_create_for_data((unsigned char*)px, BC_CAIRO_FORMAT_ARGB32, w, h, w * 4);
    cairo_t* cr = cairo_create(s);
    if (full) bc_draw_full(cr, &p->model, &p->fonts, w, h, now);
    else bc_draw_panel(cr, &p->model, &p->fonts, p->page, w, h, now);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    cairo_surface_destroy(s);
    bc_wl_commit(p->wl);
    return 1;
}

// Shows, moves or hides the surface after a change of mode.
static void present(Panel* p, double now) {
    if (p->mode == HIDDEN) {
        if (p->placedMode != HIDDEN && p->wl) bc_ilm_visible(BC_SURFACE, 0);
        p->placedMode = HIDDEN;
        return;
    }
    if (!p->wl) {
        if (now < p->nextOpen) return;
        p->wl = bc_wl_open(BC_SURFACE);
        if (!p->wl) {
            p->nextOpen = now + 5;
            return;
        }
    }
    // At most 15 frames a second (12 for the larger live view); a change of mode draws at once.
    const double interval = p->mode == FULL ? 1 / 12.0 : 1 / 15.0;
    if (p->placedMode == p->mode && now - p->lastFrame < interval * 0.9) return;
    if (!render(p, now)) return;  // tried again at the next turn of the loop
    p->lastFrame = now;
    if (p->placedMode != p->mode) {
        // The layer manager knows the surface once it has a buffer: draw first, place after.
        const int full = p->mode == FULL;
        const int ok = full ? bc_ilm_place(BC_SURFACE, BC_LAYER, BC_FULL_X, BC_FULL_Y, BC_FULL_W, BC_FULL_H)
                            : bc_ilm_place(BC_SURFACE, BC_LAYER, BC_PANEL_X, BC_PANEL_Y, BC_PANEL_W, BC_PANEL_H);
        if (ok && bc_ilm_visible(BC_SURFACE, 1)) {
            p->placedMode = p->mode;
            fprintf(stderr, "bordcomputer: %s shown\n", full ? "live view" : "panel");
        } else {
            fprintf(stderr, "bordcomputer: the layer manager refused the surface\n");
        }
    }
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    const char* data = getenv("BORDCOMPUTER_DATA");
    if (data && *data) snprintf(g_samples, sizeof(g_samples), "%s/cds-samples.txt", data);
    static Panel p;
    bc_model_init(&p.model);
    if (!load_fonts(&p.fonts)) {
        fprintf(stderr, "bordcomputer: no font found\n");
        return 1;
    }
    fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    char buf[8192];
    size_t used = 0;
    double last = monotonic();
    int open = 1;
    while (open) {
        const double now = monotonic();
        const int fps = p.mode == FULL ? 12 : 15;
        struct pollfd fds[2] = {{0, POLLIN, 0}, {p.wl ? bc_wl_fd(p.wl) : -1, POLLIN, 0}};
        const int wait = p.mode == HIDDEN ? 1000 : 1000 / fps;
        if (poll(fds, 2, wait) < 0 && errno != EINTR) break;
        if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            for (;;) {
                const ssize_t n = read(0, buf + used, sizeof(buf) - 1 - used);
                if (n < 0 && errno == EINTR) continue;
                if (n < 0) break;  // EAGAIN: all read
                if (n == 0) {
                    open = 0;
                    break;
                }
                used += (size_t)n;
                buf[used] = 0;
                char* line = buf;
                char* nl;
                while ((nl = strchr(line, '\n'))) {
                    *nl = 0;
                    command(&p, line, now);
                    line = nl + 1;
                }
                used = strlen(line);
                memmove(buf, line, used);
                if (used >= sizeof(buf) - 1) used = 0;  // a line longer than the buffer is dropped
            }
        }
        if (p.wl && !bc_wl_dispatch(p.wl)) {
            fprintf(stderr, "bordcomputer: compositor connection lost\n");
            bc_wl_close(p.wl);
            p.wl = NULL;
            p.placedMode = HIDDEN;
            p.nextOpen = now + 5;
        }
        const double t = monotonic();
        if (p.demo) bc_model_demo(&p.model, t, p.demo == 1);
        bc_model_tick(&p.model, t, t - last);
        last = t;
        present(&p, t);
    }
    if (p.wl) {
        bc_ilm_visible(BC_SURFACE, 0);
        bc_ilm_remove(BC_SURFACE, BC_LAYER);
        bc_wl_close(p.wl);
    }
    return 0;
}
