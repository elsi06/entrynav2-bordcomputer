// The few cairo and FreeType functions the panel draws with, declared here so the same source builds against the
// car's libcairo.so.2 / libfreetype.so.6 (no headers ship with the car) and against a desktop cairo for the preview.
// Every type is opaque or a plain C struct whose layout cairo documents as stable.
#ifndef BC_GFX_API_H
#define BC_GFX_API_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;
typedef struct _cairo_pattern cairo_pattern_t;
typedef struct _cairo_font_face cairo_font_face_t;
typedef int cairo_status_t;
typedef int cairo_format_t;
typedef int cairo_line_cap_t;
typedef int cairo_line_join_t;
typedef int cairo_operator_t;

typedef struct {
    double x_bearing, y_bearing, width, height, x_advance, y_advance;
} cairo_text_extents_t;

#define BC_CAIRO_FORMAT_ARGB32 0
#define BC_CAIRO_LINE_CAP_BUTT 0
#define BC_CAIRO_LINE_CAP_ROUND 1
#define BC_CAIRO_LINE_JOIN_ROUND 1
#define BC_CAIRO_OPERATOR_CLEAR 0
#define BC_CAIRO_OPERATOR_SOURCE 1
#define BC_CAIRO_OPERATOR_OVER 2

cairo_surface_t* cairo_image_surface_create_for_data(unsigned char* data, cairo_format_t format, int width,
                                                     int height, int stride);
cairo_surface_t* cairo_image_surface_create(cairo_format_t format, int width, int height);
unsigned char* cairo_image_surface_get_data(cairo_surface_t* surface);
int cairo_image_surface_get_stride(cairo_surface_t* surface);
void cairo_surface_flush(cairo_surface_t* surface);
void cairo_surface_destroy(cairo_surface_t* surface);
cairo_status_t cairo_surface_write_to_png(cairo_surface_t* surface, const char* filename);

cairo_t* cairo_create(cairo_surface_t* target);
void cairo_destroy(cairo_t* cr);
void cairo_save(cairo_t* cr);
void cairo_restore(cairo_t* cr);
void cairo_set_operator(cairo_t* cr, cairo_operator_t op);
void cairo_set_source_rgba(cairo_t* cr, double r, double g, double b, double a);
void cairo_set_source(cairo_t* cr, cairo_pattern_t* source);
void cairo_set_source_surface(cairo_t* cr, cairo_surface_t* surface, double x, double y);
void cairo_set_line_width(cairo_t* cr, double width);
void cairo_set_line_cap(cairo_t* cr, cairo_line_cap_t cap);
void cairo_set_line_join(cairo_t* cr, cairo_line_join_t join);
void cairo_translate(cairo_t* cr, double tx, double ty);
void cairo_new_path(cairo_t* cr);
void cairo_new_sub_path(cairo_t* cr);
void cairo_close_path(cairo_t* cr);
void cairo_move_to(cairo_t* cr, double x, double y);
void cairo_line_to(cairo_t* cr, double x, double y);
void cairo_curve_to(cairo_t* cr, double x1, double y1, double x2, double y2, double x3, double y3);
void cairo_arc(cairo_t* cr, double xc, double yc, double radius, double angle1, double angle2);
void cairo_arc_negative(cairo_t* cr, double xc, double yc, double radius, double angle1, double angle2);
void cairo_rectangle(cairo_t* cr, double x, double y, double width, double height);
void cairo_paint(cairo_t* cr);
void cairo_fill(cairo_t* cr);
void cairo_fill_preserve(cairo_t* cr);
void cairo_stroke(cairo_t* cr);
void cairo_stroke_preserve(cairo_t* cr);
void cairo_clip(cairo_t* cr);
void cairo_reset_clip(cairo_t* cr);

cairo_pattern_t* cairo_pattern_create_linear(double x0, double y0, double x1, double y1);
cairo_pattern_t* cairo_pattern_create_radial(double cx0, double cy0, double r0, double cx1, double cy1, double r1);
void cairo_pattern_add_color_stop_rgba(cairo_pattern_t* pattern, double offset, double r, double g, double b,
                                       double a);
void cairo_pattern_destroy(cairo_pattern_t* pattern);

void cairo_set_font_face(cairo_t* cr, cairo_font_face_t* font_face);
void cairo_set_font_size(cairo_t* cr, double size);
void cairo_show_text(cairo_t* cr, const char* utf8);
void cairo_text_extents(cairo_t* cr, const char* utf8, cairo_text_extents_t* extents);
void cairo_font_face_destroy(cairo_font_face_t* font_face);

// FreeType: only what loading a font file takes. FT_Long is a C long on every target.
typedef struct FT_LibraryRec_* FT_Library;
typedef struct FT_FaceRec_* FT_Face;
int FT_Init_FreeType(FT_Library* library);
int FT_New_Face(FT_Library library, const char* path, long face_index, FT_Face* face);
cairo_font_face_t* cairo_ft_font_face_create_for_ft_face(FT_Face face, int load_flags);

#ifdef __cplusplus
}
#endif

#endif
