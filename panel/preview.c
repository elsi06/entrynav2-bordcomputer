// Host preview: draws every page and the live view with demo values onto an iDrive screenshot, as PNG files.
//   preview <regular.ttf> <bold.ttf> <screenshot.png | -> <output dir> [electric|combustion] [en]
#include <stdio.h>
#include <string.h>

#include "draw.h"

cairo_surface_t* cairo_image_surface_create_from_png(const char* filename);

static cairo_font_face_t* font(FT_Library lib, const char* path) {
    FT_Face face;
    if (FT_New_Face(lib, path, 0, &face)) {
        fprintf(stderr, "cannot load %s\n", path);
        return NULL;
    }
    return cairo_ft_font_face_create_for_ft_face(face, 0);
}

static void compose(const char* backdrop, cairo_surface_t* layer, int x, int y, const char* out) {
    cairo_surface_t* screen = cairo_image_surface_create(BC_CAIRO_FORMAT_ARGB32, 1280, 480);
    cairo_t* cr = cairo_create(screen);
    if (strcmp(backdrop, "-")) {
        cairo_surface_t* bg = cairo_image_surface_create_from_png(backdrop);
        cairo_set_source_surface(cr, bg, 0, 0);
        cairo_paint(cr);
        cairo_surface_destroy(bg);
    } else {
        cairo_set_source_rgba(cr, 0.05, 0.2, 0.27, 1);
        cairo_paint(cr);
    }
    cairo_set_source_surface(cr, layer, x, y);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_write_to_png(screen, out);
    cairo_surface_destroy(screen);
}

int main(int argc, char** argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: %s regular.ttf bold.ttf screenshot.png|- outdir [electric|combustion] [en]\n", argv[0]);
        return 2;
    }
    FT_Library lib;
    FT_Init_FreeType(&lib);
    BcFonts fonts = {font(lib, argv[1]), font(lib, argv[2])};
    if (!fonts.regular || !fonts.bold) return 1;
    const int electric = argc < 6 || strcmp(argv[5], "combustion");
    BcModel m;
    bc_model_init(&m);
    if (argc > 6) bc_model_language(&m, argv[6]);
    // five minutes of driving, so the graphs are full
    double t = 1000;
    for (int i = 0; i < 3000; ++i, t += 0.1) {
        bc_model_demo(&m, t, electric);
        bc_model_tick(&m, t, 0.1);
    }
    static const char* const names[PAGE_COUNT] = {"overview", "energy", "trip", "drive"};
    char out[512];
    for (int page = 0; page < PAGE_COUNT; ++page) {
        cairo_surface_t* s = cairo_image_surface_create(BC_CAIRO_FORMAT_ARGB32, BC_PANEL_W, BC_PANEL_H);
        cairo_t* cr = cairo_create(s);
        bc_draw_panel(cr, &m, &fonts, page, BC_PANEL_W, BC_PANEL_H, t);
        cairo_destroy(cr);
        snprintf(out, sizeof(out), "%s/panel-%s.png", argv[4], names[page]);
        compose(argv[3], s, BC_PANEL_X, BC_PANEL_Y, out);
        cairo_surface_destroy(s);
    }
    cairo_surface_t* s = cairo_image_surface_create(BC_CAIRO_FORMAT_ARGB32, BC_FULL_W, BC_FULL_H);
    cairo_t* cr = cairo_create(s);
    bc_draw_full(cr, &m, &fonts, BC_FULL_W, BC_FULL_H, t);
    cairo_destroy(cr);
    snprintf(out, sizeof(out), "%s/live.png", argv[4]);
    compose(argv[3], s, BC_FULL_X, BC_FULL_Y, out);
    cairo_surface_destroy(s);
    // the Go-Kart colour world of a MINI in Sport
    BcModel sport = m;
    sport.brand = BC_BRAND_MINI;
    sport.fesMode = 1;
    sport.sport = 1;
    s = cairo_image_surface_create(BC_CAIRO_FORMAT_ARGB32, BC_FULL_W, BC_FULL_H);
    cr = cairo_create(s);
    bc_draw_full(cr, &sport, &fonts, BC_FULL_W, BC_FULL_H, t);
    cairo_destroy(cr);
    snprintf(out, sizeof(out), "%s/live-gokart.png", argv[4]);
    compose(argv[3], s, BC_FULL_X, BC_FULL_Y, out);
    cairo_surface_destroy(s);
    s = cairo_image_surface_create(BC_CAIRO_FORMAT_ARGB32, BC_PANEL_W, BC_PANEL_H);
    cr = cairo_create(s);
    bc_draw_panel(cr, &sport, &fonts, PAGE_OVERVIEW, BC_PANEL_W, BC_PANEL_H, t);
    cairo_destroy(cr);
    snprintf(out, sizeof(out), "%s/panel-overview-gokart.png", argv[4]);
    compose(argv[3], s, BC_PANEL_X, BC_PANEL_Y, out);
    cairo_surface_destroy(s);
    // without any value: what a car that sends nothing shows
    BcModel empty;
    bc_model_init(&empty);
    s = cairo_image_surface_create(BC_CAIRO_FORMAT_ARGB32, BC_PANEL_W, BC_PANEL_H);
    cr = cairo_create(s);
    bc_draw_panel(cr, &empty, &fonts, PAGE_OVERVIEW, BC_PANEL_W, BC_PANEL_H, t);
    cairo_destroy(cr);
    snprintf(out, sizeof(out), "%s/panel-empty.png", argv[4]);
    compose(argv[3], s, BC_PANEL_X, BC_PANEL_Y, out);
    cairo_surface_destroy(s);
    return 0;
}
