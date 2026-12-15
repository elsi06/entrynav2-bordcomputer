// Draws the panel pages and the full-screen live view with cairo. Pure drawing: no I/O, no clock.
#ifndef BC_DRAW_H
#define BC_DRAW_H

#include "gfx_api.h"
#include "model.h"
#include "pages.h"


typedef struct {
    cairo_font_face_t* regular;
    cairo_font_face_t* bold;
} BcFonts;

// The panel: page, PAGE_* (w x h, normally BC_PANEL_W x BC_PANEL_H). now: monotonic seconds, for the ages.
void bc_draw_panel(cairo_t* cr, const BcModel* m, const BcFonts* f, int page, int w, int h, double now);
// The live view (normally BC_FULL_W x BC_FULL_H).
void bc_draw_full(cairo_t* cr, const BcModel* m, const BcFonts* f, int w, int h, double now);

#endif
