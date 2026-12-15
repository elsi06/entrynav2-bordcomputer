// Draws the 80 x 80 entry icon: a white gauge with its needle, on transparency (iDrive tints it).
//   make_icon <out.png>
#include <math.h>

#include "../panel/gfx_api.h"

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const double pi = 3.14159265358979323846, cx = 40, cy = 44, r = 29;
    cairo_surface_t* s = cairo_image_surface_create(BC_CAIRO_FORMAT_ARGB32, 80, 80);
    cairo_t* cr = cairo_create(s);
    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    cairo_set_line_cap(cr, BC_CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 6);
    cairo_arc(cr, cx, cy, r, pi * 0.8, pi * 2.2);
    cairo_stroke(cr);
    cairo_set_line_width(cr, 3);
    for (int i = 0; i <= 4; ++i) {
        const double a = pi * 0.8 + pi * 1.4 * i / 4;
        cairo_move_to(cr, cx + (r - 10) * cos(a), cy + (r - 10) * sin(a));
        cairo_line_to(cr, cx + (r - 6) * cos(a), cy + (r - 6) * sin(a));
    }
    cairo_stroke(cr);
    const double a = pi * 1.72;
    cairo_set_line_width(cr, 5);
    cairo_move_to(cr, cx, cy);
    cairo_line_to(cr, cx + (r - 8) * cos(a), cy + (r - 8) * sin(a));
    cairo_stroke(cr);
    cairo_arc(cr, cx, cy, 5.5, 0, 2 * pi);
    cairo_fill(cr);
    cairo_rectangle(cr, cx - 13, cy + 18, 26, 6);
    cairo_fill(cr);
    cairo_destroy(cr);
    return cairo_surface_write_to_png(s, argv[1]);
}
