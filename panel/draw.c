#include "draw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "text.h"

// ---- palette: the iDrive's colour worlds -----------------------------------------------------------------------------
// Two worlds from the car's own colour registry (mini/id6l/widget/CID_colorregistry.pbc): Lounge, the deep teal with
// the cyan arc (CID_MINI_GLOBAL_*), and Go-Kart, anthracite with red (CID_MINI_GOKART_*). theme() mixes them by
// BcModel.sport for every frame, so a change of driving mode fades as on the iDrive.
typedef struct {
    double r, g, b;
} Rgb;
typedef struct {
    Rgb text, soft, dim, accent, accent2, violet;
    Rgb cardTop, cardBottom, fullInner, fullOuter;
} Theme;
static const Theme kLounge = {
    {0.93, 0.97, 1.00}, {0.64, 0.78, 0.86}, {0.42, 0.54, 0.62},
    {0.451, 0.969, 1.000},  // MAIN_CURSOR #73F7FF
    {0.38, 0.93, 0.66}, {0.64, 0.56, 1.00},
    {0.040, 0.125, 0.180}, {0.016, 0.060, 0.098}, {0.055, 0.180, 0.245}, {0.012, 0.045, 0.075}};
static const Theme kGokart = {
    {0.96, 0.96, 0.97}, {0.624, 0.686, 0.733},  // CCP_BASE #9FAFBB
    {0.404, 0.439, 0.463},                      // MAIN_DOTS #677076
    {0.890, 0.024, 0.075},                      // CONTROLLER_BLUE #E30613
    {1.00, 0.45, 0.33}, {0.78, 0.80, 0.84},
    {0.098, 0.133, 0.149},  // PANEL_POPUP #192226
    {0.016, 0.024, 0.027},  // BACKGROUND_SHADOW #040607
    {0.137, 0.157, 0.173},  // CONTROLLER_INNER #23282C
    {0.016, 0.024, 0.027}};
static Rgb kText, kSoft, kDim, kCyan, kGreen, kViolet;
static Rgb kCardTop, kCardBottom, kFullInner, kFullOuter;
static const Rgb kAmber = {1.00, 0.72, 0.30};
static const Rgb kRed = {1.00, 0.38, 0.44};

static Rgb mix(Rgb a, Rgb b, double t) {
    return (Rgb){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

static void theme(const BcModel* m) {
    const double t = m->sport < 0 ? 0 : m->sport > 1 ? 1 : m->sport;
    kText = mix(kLounge.text, kGokart.text, t);
    kSoft = mix(kLounge.soft, kGokart.soft, t);
    kDim = mix(kLounge.dim, kGokart.dim, t);
    kCyan = mix(kLounge.accent, kGokart.accent, t);
    kGreen = mix(kLounge.accent2, kGokart.accent2, t);
    kViolet = mix(kLounge.violet, kGokart.violet, t);
    kCardTop = mix(kLounge.cardTop, kGokart.cardTop, t);
    kCardBottom = mix(kLounge.cardBottom, kGokart.cardBottom, t);
    kFullInner = mix(kLounge.fullInner, kGokart.fullInner, t);
    kFullOuter = mix(kLounge.fullOuter, kGokart.fullOuter, t);
}

// The driving mode's colour as the iDrive shows it: MINI's Sport/Mid/Green, or BMW's
// Sport_Active/Comfort_Active/Eco_Active (common/widget/colorregistry.pbc).
static Rgb mode_colour(const BcModel* m) {
    static const Rgb mini[4] = {{0, 0, 0}, {0.890, 0.024, 0.075}, {0.451, 0.969, 1.000}, {0.208, 1.000, 0.278}};
    static const Rgb bmw[4] = {{0, 0, 0}, {1.000, 0.294, 0.000}, {0.592, 0.714, 0.749}, {0.157, 0.494, 0.757}};
    const int g = bc_fes_group(m->fesMode);
    return m->brand == BC_BRAND_MINI ? mini[g] : bmw[g];
}

static const double kPi = 3.14159265358979323846;

static void rgba(cairo_t* cr, Rgb c, double a) {
    cairo_set_source_rgba(cr, c.r, c.g, c.b, a);
}

static double clamp01(double v) {
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

// ---- text -----------------------------------------------------------------------------------------------------------
enum { LEFT, CENTER, RIGHT };

// Draws s with its baseline at y; returns its advance.
static double text(cairo_t* cr, cairo_font_face_t* font, double size, double x, double y, const char* s, int align,
                   Rgb c, double a) {
    cairo_set_font_face(cr, font);
    cairo_set_font_size(cr, size);
    cairo_text_extents_t e;
    cairo_text_extents(cr, s, &e);
    const double w = e.x_advance;
    cairo_move_to(cr, align == CENTER ? x - w / 2 : align == RIGHT ? x - w : x, y);
    rgba(cr, c, a);
    cairo_show_text(cr, s);
    return w;
}

static double advance(cairo_t* cr, cairo_font_face_t* font, double size, const char* s) {
    cairo_set_font_face(cr, font);
    cairo_set_font_size(cr, size);
    cairo_text_extents_t e;
    cairo_text_extents(cr, s, &e);
    return e.x_advance;
}

// A small upper-case caption, letter-spaced as the iDrive's section headers.
static void caption(cairo_t* cr, const BcFonts* f, double x, double y, const char* s, int align, Rgb c) {
    char up[64];
    int n = 0;
    for (const unsigned char* p = (const unsigned char*)s; *p && n < 62; ++p) {
        unsigned char ch = *p;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        // UTF-8 ä ö ü (C3 A4/B6/BC) to Ä Ö Ü (C3 84/96/9C)
        if (n && (unsigned char)up[n - 1] == 0xC3 && (ch == 0xA4 || ch == 0xB6 || ch == 0xBC)) ch -= 0x20;
        up[n++] = (char)ch;
    }
    up[n] = 0;
    // Letter spacing: one glyph at a time, so multi-byte characters stay together.
    double total = 0, adv[64];
    char glyph[8];
    int count = 0, starts[64];
    for (int i = 0; i < n;) {
        int len = 1;
        const unsigned char ch = (unsigned char)up[i];
        if (ch >= 0xF0) len = 4;
        else if (ch >= 0xE0) len = 3;
        else if (ch >= 0xC0) len = 2;
        memcpy(glyph, up + i, len);
        glyph[len] = 0;
        starts[count] = i;
        adv[count] = advance(cr, f->bold, 12.5, glyph) + 1.4;
        total += adv[count++];
        i += len;
    }
    double cx = align == CENTER ? x - total / 2 : align == RIGHT ? x - total : x;
    for (int i = 0; i < count; ++i) {
        const int len = (i + 1 < count ? starts[i + 1] : n) - starts[i];
        memcpy(glyph, up + starts[i], len);
        glyph[len] = 0;
        text(cr, f->bold, 12.5, cx, y, glyph, LEFT, c, 0.9);
        cx += adv[i];
    }
}

// A big value with its unit after it: "78" "%". Returns the total width.
static double value_unit(cairo_t* cr, const BcFonts* f, double size, double x, double y, const char* v,
                         const char* unit, int align, Rgb c, int known) {
    const double unitSize = size * 0.42 < 11 ? 11 : size * 0.42;
    const double wv = advance(cr, f->bold, size, v);
    const double wu = unit && *unit ? advance(cr, f->regular, unitSize, unit) + size * 0.14 : 0;
    const double total = wv + wu;
    double left = align == CENTER ? x - total / 2 : align == RIGHT ? x - total : x;
    text(cr, f->bold, size, left, y, v, LEFT, known ? c : kDim, known ? 1 : 0.8);
    if (wu > 0) text(cr, f->regular, unitSize, left + wv + size * 0.14, y, unit, LEFT, kSoft, known ? 0.95 : 0.6);
    return total;
}

// ---- shapes ---------------------------------------------------------------------------------------------------------
static void rounded(cairo_t* cr, double x, double y, double w, double h, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -kPi / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, kPi / 2);
    cairo_arc(cr, x + r, y + h - r, r, kPi / 2, kPi);
    cairo_arc(cr, x + r, y + r, r, kPi, 3 * kPi / 2);
    cairo_close_path(cr);
}

// The glass card everything sits on: dark teal, a faint cyan rim and a soft light from the top.
static void card(cairo_t* cr, double x, double y, double w, double h, double r) {
    cairo_pattern_t* bg = cairo_pattern_create_linear(0, y, 0, y + h);
    cairo_pattern_add_color_stop_rgba(bg, 0, kCardTop.r, kCardTop.g, kCardTop.b, 0.90);
    cairo_pattern_add_color_stop_rgba(bg, 1, kCardBottom.r, kCardBottom.g, kCardBottom.b, 0.94);
    rounded(cr, x, y, w, h, r);
    cairo_set_source(cr, bg);
    cairo_fill(cr);
    cairo_pattern_destroy(bg);
    cairo_pattern_t* glow = cairo_pattern_create_radial(x + w * 0.3, y - h * 0.1, 0, x + w * 0.3, y - h * 0.1, w * 0.9);
    cairo_pattern_add_color_stop_rgba(glow, 0, kCyan.r, kCyan.g, kCyan.b, 0.10);
    cairo_pattern_add_color_stop_rgba(glow, 1, kCyan.r, kCyan.g, kCyan.b, 0);
    rounded(cr, x, y, w, h, r);
    cairo_set_source(cr, glow);
    cairo_fill(cr);
    cairo_pattern_destroy(glow);
    rounded(cr, x + 0.5, y + 0.5, w - 1, h - 1, r);
    cairo_pattern_t* rim = cairo_pattern_create_linear(0, y, 0, y + h);
    cairo_pattern_add_color_stop_rgba(rim, 0, kCyan.r, kCyan.g, kCyan.b, 0.32);
    cairo_pattern_add_color_stop_rgba(rim, 1, kCyan.r, kCyan.g, kCyan.b, 0.06);
    cairo_set_source(cr, rim);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    cairo_pattern_destroy(rim);
}

// An inner tile: a lighter, borderless rounded field.
static void tile(cairo_t* cr, double x, double y, double w, double h) {
    rounded(cr, x, y, w, h, 12);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.045);
    cairo_fill(cr);
}

static void hline(cairo_t* cr, double x0, double x1, double y) {
    cairo_move_to(cr, x0, y + 0.5);
    cairo_line_to(cr, x1, y + 0.5);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.08);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

// An arc from angle a0 sweeping sweep radians, filled to frac with a gradient from c0 to c1, glowing.
static void arc_gauge(cairo_t* cr, double cx, double cy, double r, double width, double a0, double sweep,
                      double frac, Rgb c0, Rgb c1, int known) {
    cairo_set_line_cap(cr, BC_CAIRO_LINE_CAP_ROUND);
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, r, a0, a0 + sweep);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.07);
    cairo_set_line_width(cr, width);
    cairo_stroke(cr);
    frac = clamp01(frac);
    if (!known || frac <= 0.001) return;
    const double a1 = a0 + sweep * frac;
    cairo_pattern_t* g = cairo_pattern_create_linear(cx - r, cy + r, cx + r, cy - r);
    cairo_pattern_add_color_stop_rgba(g, 0, c0.r, c0.g, c0.b, 1);
    cairo_pattern_add_color_stop_rgba(g, 1, c1.r, c1.g, c1.b, 1);
    // glow: two wide faint passes under the bright one
    for (int pass = 0; pass < 3; ++pass) {
        const double w = pass == 0 ? width * 2.6 : pass == 1 ? width * 1.7 : width;
        const double a = pass == 0 ? 0.08 : pass == 1 ? 0.16 : 1;
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, r, a0, a1);
        if (pass < 2) {
            cairo_set_source_rgba(cr, c1.r, c1.g, c1.b, a);
        } else {
            cairo_set_source(cr, g);
        }
        cairo_set_line_width(cr, w);
        cairo_stroke(cr);
    }
    cairo_pattern_destroy(g);
    // the bright tip
    cairo_new_path(cr);
    cairo_arc(cr, cx + r * cos(a1), cy + r * sin(a1), width * 0.32, 0, 2 * kPi);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
    cairo_fill(cr);
}

// Tick marks around a gauge: count + 1 marks, every major-th one longer and labelled with label(i).
static void ticks(cairo_t* cr, const BcFonts* f, double cx, double cy, double r, double a0, double sweep, int count,
                  int major, double labelStep, double labelSize) {
    cairo_set_line_cap(cr, BC_CAIRO_LINE_CAP_BUTT);
    for (int i = 0; i <= count; ++i) {
        const double a = a0 + sweep * i / count;
        const int big = i % major == 0;
        const double r0 = r - (big ? 9 : 5), r1 = r;
        cairo_move_to(cr, cx + r0 * cos(a), cy + r0 * sin(a));
        cairo_line_to(cr, cx + r1 * cos(a), cy + r1 * sin(a));
        cairo_set_source_rgba(cr, 1, 1, 1, big ? 0.38 : 0.16);
        cairo_set_line_width(cr, big ? 1.6 : 1);
        cairo_stroke(cr);
        if (big && labelSize > 0) {
            char s[16];
            snprintf(s, sizeof(s), "%.0f", labelStep * i / major);
            const double rl = r - 9 - labelSize * 0.95;
            text(cr, f->regular, labelSize, cx + rl * cos(a), cy + rl * sin(a) + labelSize * 0.36, s, CENTER, kDim,
                 0.9);
        }
    }
}

// The last samples of a history as a line with a fading area under it. Fixed scale lo..hi; zero line when lo < 0.
static void sparkline(cairo_t* cr, double x, double y, double w, double h, const BcHistory* hs, double lo, double hi,
                      Rgb c, Rgb negative) {
    tile(cr, x, y, w, h);
    const double px = x + 10, pw = w - 20, py = y + 8, ph = h - 16;
    if (lo < 0) {
        const double zy = py + ph * (hi / (hi - lo));
        cairo_move_to(cr, px, zy);
        cairo_line_to(cr, px + pw, zy);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    if (hs->count < 2) return;
    const int n = hs->count;
    const int first = (hs->head - n + BC_HISTORY) % BC_HISTORY;
    // x by sample position in the full window, so a fresh history grows from the right
    double xs[BC_HISTORY], ys[BC_HISTORY];
    for (int i = 0; i < n; ++i) {
        const double v = hs->sample[(first + i) % BC_HISTORY];
        xs[i] = px + pw * (BC_HISTORY - n + i) / (double)(BC_HISTORY - 1);
        ys[i] = py + ph * (1 - clamp01((v - lo) / (hi - lo)));
    }
    const double base = lo < 0 ? py + ph * (hi / (hi - lo)) : py + ph;
    cairo_new_path(cr);
    cairo_move_to(cr, xs[0], base);
    for (int i = 0; i < n; ++i) cairo_line_to(cr, xs[i], ys[i]);
    cairo_line_to(cr, xs[n - 1], base);
    cairo_close_path(cr);
    cairo_pattern_t* fill = cairo_pattern_create_linear(0, py, 0, py + ph);
    cairo_pattern_add_color_stop_rgba(fill, 0, c.r, c.g, c.b, 0.30);
    cairo_pattern_add_color_stop_rgba(fill, 1, c.r, c.g, c.b, 0.0);
    cairo_set_source(cr, fill);
    cairo_fill(cr);
    cairo_pattern_destroy(fill);
    cairo_new_path(cr);
    for (int i = 0; i < n; ++i) (i ? cairo_line_to : cairo_move_to)(cr, xs[i], ys[i]);
    cairo_set_line_join(cr, BC_CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_width(cr, 2);
    rgba(cr, c, 1);
    cairo_stroke(cr);
    if (lo < 0) {  // what lies under zero (recuperation) in its own colour
        cairo_save(cr);
        cairo_rectangle(cr, px, base, pw, py + ph - base);
        cairo_clip(cr);
        cairo_new_path(cr);
        for (int i = 0; i < n; ++i) (i ? cairo_line_to : cairo_move_to)(cr, xs[i], ys[i]);
        rgba(cr, negative, 1);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
    cairo_new_path(cr);
    cairo_arc(cr, xs[n - 1], ys[n - 1], 3.5, 0, 2 * kPi);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
    cairo_fill(cr);
}

// A horizontal level bar with its caption and value above it.
static void level_bar(cairo_t* cr, const BcFonts* f, double x, double y, double w, const char* label,
                      const char* value, const char* unit, double frac, Rgb c0, Rgb c1, int known) {
    caption(cr, f, x, y, label, LEFT, kSoft);
    value_unit(cr, f, 17, x + w, y + 1, value, unit, RIGHT, kText, known);
    const double by = y + 9, bh = 6;
    rounded(cr, x, by, w, bh, bh / 2);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.08);
    cairo_fill(cr);
    if (!known) return;
    frac = clamp01(frac);
    if (frac < 0.02) frac = 0.02;
    cairo_pattern_t* g = cairo_pattern_create_linear(x, 0, x + w, 0);
    cairo_pattern_add_color_stop_rgba(g, 0, c0.r, c0.g, c0.b, 1);
    cairo_pattern_add_color_stop_rgba(g, 1, c1.r, c1.g, c1.b, 1);
    rounded(cr, x, by, w * frac, bh, bh / 2);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
}

// A caption over a value with its unit.
static void stat(cairo_t* cr, const BcFonts* f, double x, double y, const char* label, const char* value,
                 const char* unit, int align, double size, int known) {
    caption(cr, f, x, y, label, align, kSoft);
    value_unit(cr, f, size, x, y + 6 + size * 0.92, value, unit, align, kText, known);
}

// A rounded label with a coloured dot: the charging state.
static void chip(cairo_t* cr, const BcFonts* f, double x, double y, const char* s, Rgb c) {
    const double w = advance(cr, f->bold, 13, s) + 34, h = 26;
    rounded(cr, x, y, w, h, h / 2);
    rgba(cr, c, 0.14);
    cairo_fill_preserve(cr);
    rgba(cr, c, 0.45);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    cairo_new_path(cr);
    cairo_arc(cr, x + 14, y + h / 2, 4, 0, 2 * kPi);
    rgba(cr, c, 1);
    cairo_fill(cr);
    text(cr, f->bold, 13, x + 24, y + 17.5, s, LEFT, kText, 1);
}

// The G-meter: rings at 0.5 g and 1 g, the trail of the last positions and the dot. Lateral right, braking down.
static void gmeter(cairo_t* cr, const BcFonts* f, const BcModel* m, double cx, double cy, double r, double now) {
    const int known = bc_known(m, V_ACC_LAT, now) || bc_known(m, V_ACC_LONG, now);
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, r, 0, 2 * kPi);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.04);
    cairo_fill(cr);
    for (int i = 1; i <= 2; ++i) {
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, r * i / 2, 0, 2 * kPi);
        cairo_set_source_rgba(cr, 1, 1, 1, i == 2 ? 0.16 : 0.09);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    cairo_move_to(cr, cx - r, cy);
    cairo_line_to(cr, cx + r, cy);
    cairo_move_to(cr, cx, cy - r);
    cairo_line_to(cr, cx, cy + r);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.07);
    cairo_stroke(cr);
    const double d = 0.7071;
    text(cr, f->regular, 10.5, cx + r * 0.5 * d + 3, cy - r * 0.5 * d - 3, m->german ? "0,5" : "0.5", LEFT, kDim, 0.9);
    text(cr, f->regular, 10.5, cx + r * d + 3, cy - r * d - 3, "1 g", LEFT, kDim, 0.9);
    if (!known) return;
    const double scale = r / 9.81;  // 1 g on the outer ring
    for (int i = m->trailCount - 1; i >= 1; --i) {
        const double a = 0.5 * (1 - i / (double)m->trailCount);
        cairo_new_path(cr);
        cairo_arc(cr, cx + m->trailX[i] * scale, cy + m->trailY[i] * scale, 3.2 * (1 - i / 30.0), 0, 2 * kPi);
        rgba(cr, kCyan, a);
        cairo_fill(cr);
    }
    const double dx = cx + clamp01(fabs(m->shown[V_ACC_LAT]) / 12) * 12 * scale * (m->shown[V_ACC_LAT] < 0 ? -1 : 1);
    const double dy =
        cy + clamp01(fabs(m->shown[V_ACC_LONG]) / 12) * 12 * scale * (m->shown[V_ACC_LONG] < 0 ? -1 : 1);
    cairo_pattern_t* glow = cairo_pattern_create_radial(dx, dy, 0, dx, dy, 18);
    cairo_pattern_add_color_stop_rgba(glow, 0, kCyan.r, kCyan.g, kCyan.b, 0.55);
    cairo_pattern_add_color_stop_rgba(glow, 1, kCyan.r, kCyan.g, kCyan.b, 0);
    cairo_new_path(cr);
    cairo_arc(cr, dx, dy, 18, 0, 2 * kPi);
    cairo_set_source(cr, glow);
    cairo_fill(cr);
    cairo_pattern_destroy(glow);
    cairo_new_path(cr);
    cairo_arc(cr, dx, dy, 6, 0, 2 * kPi);
    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    cairo_fill(cr);
}

// A compass rose strip: the heading as a letter and degrees, with a small needle.
static void compass(cairo_t* cr, const BcFonts* f, const BcModel* m, double cx, double cy, double r, double now) {
    const int known = bc_known(m, V_HEADING, now);
    cairo_new_path(cr);
    cairo_arc(cr, cx, cy, r, 0, 2 * kPi);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.05);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.14);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    static const char* const kNames[] = {"N", "O", "S", "W"};
    static const char* const kNamesEn[] = {"N", "E", "S", "W"};
    for (int i = 0; i < 4; ++i) {
        const double a = -kPi / 2 + i * kPi / 2;
        text(cr, f->bold, 9.5, cx + (r - 8) * cos(a), cy + (r - 8) * sin(a) + 3.4, (m->german ? kNames : kNamesEn)[i],
             CENTER, i == 0 ? kCyan : kDim, 1);
    }
    if (!known) return;
    const double a = m->shown[V_HEADING] * kPi / 180 - kPi / 2;
    cairo_move_to(cr, cx + (r - 16) * cos(a), cy + (r - 16) * sin(a));
    cairo_line_to(cr, cx + 5 * cos(a + kPi / 2), cy + 5 * sin(a + kPi / 2));
    cairo_line_to(cr, cx + 5 * cos(a - kPi / 2), cy + 5 * sin(a - kPi / 2));
    cairo_close_path(cr);
    rgba(cr, kCyan, 1);
    cairo_fill(cr);
}

static const char* heading_name(const BcModel* m, double deg) {
    static const char* const de[] = {"N", "NO", "O", "SO", "S", "SW", "W", "NW"};
    static const char* const en[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const int i = ((int)floor((fmod(deg, 360) + 360 + 22.5) / 45)) % 8;
    return m->german ? de[i] : en[i];
}

// ---- shared pieces --------------------------------------------------------------------------------------------------
static void fmt(const BcModel* m, char* out, int id, int decimals, double now) {
    bc_fmt(out, 24, m->shown[id], decimals, bc_known(m, id, now), m->german);
}

static int any_known(const BcModel* m, double now) {
    for (int i = 0; i < V_COUNT; ++i)
        if (bc_known(m, i, now)) return 1;
    return 0;
}

// The page title and the state of the data: DEMO, LIVE (a breathing dot) or no data.
static void header(cairo_t* cr, const BcFonts* f, const BcModel* m, double x, double y, double w, const char* title,
                   double now) {
    caption(cr, f, x, y, title, LEFT, kCyan);
    const int live = any_known(m, now);
    const Rgb c = m->demo ? kAmber : live ? kGreen : kDim;
    const double pulse = live ? 0.55 + 0.45 * sin(now * 3.2) : 0;
    cairo_new_path(cr);
    cairo_arc(cr, x + w - 8, y - 4, 7, 0, 2 * kPi);
    rgba(cr, c, 0.18 * pulse);
    cairo_fill(cr);
    cairo_new_path(cr);
    cairo_arc(cr, x + w - 8, y - 4, 3.5, 0, 2 * kPi);
    rgba(cr, c, 1);
    cairo_fill(cr);
    caption(cr, f, x + w - 20, y, m->demo ? "DEMO" : live ? "LIVE" : bc_tr(m, "Keine Daten", "No data"), RIGHT, c);
}

static void speed_gauge(cairo_t* cr, const BcFonts* f, const BcModel* m, double cx, double cy, double r,
                        double width, double size, double now) {
    const double a0 = kPi * 0.75, sweep = kPi * 1.5;
    const double top = m->shown[V_SPEED] > 180 ? 260 : 200;
    ticks(cr, f, cx, cy, r - width - 6, a0, sweep, (int)(top / 10), 2, 20, r > 120 ? 12 : 0);
    arc_gauge(cr, cx, cy, r, width, a0, sweep, m->shown[V_SPEED] / top, kGreen, kCyan, bc_known(m, V_SPEED, now));
    char v[24];
    fmt(m, v, V_SPEED, 0, now);
    text(cr, f->bold, size, cx, cy + size * 0.3, v, CENTER, bc_known(m, V_SPEED, now) ? kText : kDim, 1);
    text(cr, f->regular, size * 0.26, cx, cy + size * 0.3 + size * 0.42, "km/h", CENTER, kSoft, 1);
}

static void energy_ring(cairo_t* cr, const BcFonts* f, const BcModel* m, double cx, double cy, double r, double width,
                        double size, double now) {
    const int electric = bc_electric(m, now);
    const int id = electric ? V_SOC : V_TANK;
    const int known = bc_known(m, id, now);
    double frac = m->shown[id] / 100;
    if (!electric && m->shown[V_TANK] > 100) frac = m->shown[V_TANK] / 60;  // litres: scale to a typical tank
    const Rgb low = frac < 0.15 ? kRed : frac < 0.3 ? kAmber : kGreen;
    arc_gauge(cr, cx, cy, r, width, -kPi / 2, 2 * kPi * 0.9999, frac, low, electric ? kCyan : kGreen, known);
    char v[24];
    fmt(m, v, id, 0, now);
    const char* unit = !electric && m->shown[V_TANK] > 100 ? "l" : "%";
    value_unit(cr, f, size, cx, cy + size * 0.3, v, unit, CENTER, kText, known);
    caption(cr, f, cx, cy + size * 0.3 + 20, electric ? bc_tr(m, "Batterie", "Battery") : bc_tr(m, "Tank", "Fuel"),
            CENTER, kSoft);
}

static void charge_chip(cairo_t* cr, const BcFonts* f, const BcModel* m, double x, double y, double now) {
    if (bc_known(m, V_FAST_CHARGING, now) && m->v[V_FAST_CHARGING].value != 0) {
        chip(cr, f, x, y, bc_tr(m, "Schnellladen", "Fast charging"), kAmber);
    } else if (bc_known(m, V_SPEED, now) && m->v[V_SPEED].value > 1) {
        chip(cr, f, x, y, bc_tr(m, "Unterwegs", "Driving"), kCyan);
    } else if (bc_known(m, V_SOC, now) || bc_known(m, V_TANK, now)) {
        chip(cr, f, x, y, bc_tr(m, "Bereit", "Ready"), kGreen);
    } else {
        chip(cr, f, x, y, bc_tr(m, "Keine Daten", "No data"), kDim);
    }
}

static void duration(const BcModel* m, double seconds, char* out, int cap) {
    const int s = (int)seconds;
    if (s >= 3600) {
        snprintf(out, cap, "%d:%02d", s / 3600, s / 60 % 60);
    } else {
        snprintf(out, cap, "%d:%02d", s / 60, s % 60);
    }
    (void)m;
}

// ---- panel pages ----------------------------------------------------------------------------------------------------
static void page_overview(cairo_t* cr, const BcFonts* f, const BcModel* m, double w, double h, double now) {
    const int electric = bc_electric(m, now);
    header(cr, f, m, 22, 34, w - 44, bc_tr(m, "\xC3\x9C" "bersicht", "Overview"), now);
    speed_gauge(cr, f, m, 128, 166, 92, 11, 58, now);
    char v[24];
    const double x = 262;
    fmt(m, v, electric ? V_EV_RANGE : V_FUEL_RANGE, 0, now);
    stat(cr, f, x, 74, bc_tr(m, "Reichweite", "Range"), v, "km", LEFT, 30,
         bc_known(m, electric ? V_EV_RANGE : V_FUEL_RANGE, now));
    hline(cr, x, w - 22, 126);
    fmt(m, v, V_AVG_CONS, 1, now);
    stat(cr, f, x, 148, bc_tr(m, "\xC3\x98 Verbrauch", "\xC3\x98 Consumption"), v, bc_consumption_unit(m, now), LEFT,
         30, bc_known(m, V_AVG_CONS, now));
    hline(cr, x, w - 22, 200);
    fmt(m, v, V_EXT_TEMP, 1, now);
    stat(cr, f, x, 222, bc_tr(m, "Au\xC3\x9F" "en", "Outside"), v, "\xC2\xB0" "C", LEFT, 30,
         bc_known(m, V_EXT_TEMP, now));
    caption(cr, f, 22, 300, bc_tr(m, "Geschwindigkeit \xC2\xB7 5 min", "Speed \xC2\xB7 5 min"), LEFT, kSoft);
    sparkline(cr, 22, 310, w - 44, h - 332, &m->speed, 0, 160, kCyan, kCyan);
}

static void page_energy(cairo_t* cr, const BcFonts* f, const BcModel* m, double w, double h, double now) {
    const int electric = bc_electric(m, now);
    header(cr, f, m, 22, 34, w - 44,
           electric ? bc_tr(m, "Energie & Laden", "Energy & charging") : bc_tr(m, "Energie & Tank", "Energy & fuel"),
           now);
    energy_ring(cr, f, m, 118, 160, 78, 14, 50, now);
    char v[24];
    const double x = 236;
    charge_chip(cr, f, m, x, 56, now);
    fmt(m, v, electric ? V_EV_RANGE : V_FUEL_RANGE, 0, now);
    stat(cr, f, x, 112, bc_tr(m, "Reichweite", "Range"), v, "km", LEFT, 30,
         bc_known(m, electric ? V_EV_RANGE : V_FUEL_RANGE, now));
    hline(cr, x, w - 22, 162);
    if (electric) {
        fmt(m, v, V_BATTERY_TEMP, 0, now);
        stat(cr, f, x, 182, bc_tr(m, "Akku-Temp.", "Battery temp."), v, "\xC2\xB0" "C", LEFT, 22,
             bc_known(m, V_BATTERY_TEMP, now));
    } else {
        fmt(m, v, V_AVG_CONS, 1, now);
        stat(cr, f, x, 182, bc_tr(m, "\xC3\x98 Verbrauch", "\xC3\x98 Consumption"), v, "l/100 km", LEFT, 22,
             bc_known(m, V_AVG_CONS, now));
    }
    const int volts = m->shown[V_BATTERY] > 6 && m->shown[V_BATTERY] < 18;
    bc_fmt(v, 24, m->shown[V_BATTERY], volts ? 1 : 0, bc_known(m, V_BATTERY, now), m->german);
    stat(cr, f, x + 104, 182, bc_tr(m, "12-V-Batterie", "12 V battery"), v, volts ? "V" : "%", LEFT, 22,
         bc_known(m, V_BATTERY, now));
    caption(cr, f, 22, 286,
            electric ? bc_tr(m, "Verbrauch kWh/100 km \xC2\xB7 5 min", "Consumption kWh/100 km \xC2\xB7 5 min")
                     : bc_tr(m, "Verbrauch l/100 km \xC2\xB7 5 min", "Consumption l/100 km \xC2\xB7 5 min"),
            LEFT, kSoft);
    char avg[24];
    fmt(m, avg, V_AVG_CONS, 1, now);
    char right[48];
    snprintf(right, sizeof(right), "\xC3\x98 %s", avg);
    text(cr, f->bold, 13, w - 22, 286, right, RIGHT, kText, 0.9);
    sparkline(cr, 22, 296, w - 44, h - 318, &m->consumption, electric ? -20 : 0, electric ? 40 : 20,
              electric ? kGreen : kAmber, kViolet);
}

static void page_trip(cairo_t* cr, const BcFonts* f, const BcModel* m, double w, double h, double now) {
    header(cr, f, m, 22, 34, w - 44, bc_tr(m, "Fahrt", "Trip"), now);
    char v[24];
    const double km = bc_trip_km(m);
    bc_fmt(v, 24, km, 1, km >= 0, m->german);
    const double col = (w - 44) / 3;
    tile(cr, 22, 52, w - 44, 84);
    stat(cr, f, 22 + col * 0.5, 80, bc_tr(m, "Strecke", "Distance"), v, "km", CENTER, 26, km >= 0);
    duration(m, bc_trip_seconds(m, now), v, 24);
    stat(cr, f, 22 + col * 1.5, 80, bc_tr(m, "Dauer", "Time"), v, bc_trip_seconds(m, now) < 3600 ? "min" : "h",
         CENTER, 26, m->started != 0);
    fmt(m, v, V_AVG_SPEED, 0, now);
    stat(cr, f, 22 + col * 2.5, 80, bc_tr(m, "\xC3\x98 Tempo", "\xC3\x98 Speed"), v, "km/h", CENTER, 26,
         bc_known(m, V_AVG_SPEED, now));
    gmeter(cr, f, m, 112, 254, 92, now);
    caption(cr, f, 112, 368, bc_tr(m, "Querbeschl. / Bremsen", "Lateral / braking"), CENTER, kSoft);
    char g[24];
    const double total = sqrt(m->shown[V_ACC_LAT] * m->shown[V_ACC_LAT] + m->shown[V_ACC_LONG] * m->shown[V_ACC_LONG]);
    bc_fmt(g, 24, total / 9.81, 2, bc_known(m, V_ACC_LAT, now) || bc_known(m, V_ACC_LONG, now), m->german);
    const double x = 236;
    stat(cr, f, x, 172, bc_tr(m, "Beschleunigung", "Acceleration"), g, "g", LEFT, 30,
         bc_known(m, V_ACC_LAT, now) || bc_known(m, V_ACC_LONG, now));
    hline(cr, x, w - 22, 222);
    fmt(m, v, V_AVG_CONS, 1, now);
    stat(cr, f, x, 244, bc_tr(m, "\xC3\x98 Verbrauch", "\xC3\x98 Consumption"), v, bc_consumption_unit(m, now), LEFT,
         24, bc_known(m, V_AVG_CONS, now));
    hline(cr, x, w - 22, 288);
    fmt(m, v, V_ODO, 0, now);
    stat(cr, f, x, 310, bc_tr(m, "Kilometerstand", "Odometer"), v, "km", LEFT, 24, bc_known(m, V_ODO, now));
    (void)h;
}

static void page_drive(cairo_t* cr, const BcFonts* f, const BcModel* m, double w, double h, double now) {
    const int electric = bc_electric(m, now);
    header(cr, f, m, 22, 34, w - 44,
           electric ? bc_tr(m, "Antrieb & Umgebung", "Drive & surroundings")
                    : bc_tr(m, "Motor & Umgebung", "Engine & surroundings"),
           now);
    char v[24];
    // left: engine speed, or torque for an electric car
    const double cx = 112, cy = 150, r = 76;
    if (electric) {
        arc_gauge(cr, cx, cy, r, 10, kPi * 0.75, kPi * 1.5, fabs(m->shown[V_TORQUE]) / 300,
                  m->shown[V_TORQUE] < 0 ? kViolet : kGreen, m->shown[V_TORQUE] < 0 ? kViolet : kCyan,
                  bc_known(m, V_TORQUE, now));
        fmt(m, v, V_TORQUE, 0, now);
        text(cr, f->bold, 40, cx, cy + 12, v, CENTER, bc_known(m, V_TORQUE, now) ? kText : kDim, 1);
        text(cr, f->regular, 13, cx, cy + 32, "Nm", CENTER, kSoft, 1);
    } else {
        ticks(cr, f, cx, cy, r - 16, kPi * 0.75, kPi * 1.5, 14, 2, 1000, 0);
        arc_gauge(cr, cx, cy, r, 10, kPi * 0.75, kPi * 1.5, m->shown[V_RPM] / 7000,
                  kCyan, m->shown[V_RPM] > 5500 ? kRed : kCyan, bc_known(m, V_RPM, now));
        fmt(m, v, V_RPM, 0, now);
        text(cr, f->bold, 34, cx, cy + 10, v, CENTER, bc_known(m, V_RPM, now) ? kText : kDim, 1);
        text(cr, f->regular, 13, cx, cy + 30, "1/min", CENTER, kSoft, 1);
    }
    const double x = 222, bw = w - 22 - x;
    char s[32];
    if (electric) {
        fmt(m, v, V_BATTERY_TEMP, 0, now);
        level_bar(cr, f, x, 64, bw, bc_tr(m, "Akku", "Battery"), v, "\xC2\xB0" "C", (m->shown[V_BATTERY_TEMP] + 10) / 60, kCyan,
                  m->shown[V_BATTERY_TEMP] > 40 ? kRed : kGreen, bc_known(m, V_BATTERY_TEMP, now));
    } else {
        fmt(m, v, V_ENGINE_TEMP, 0, now);
        level_bar(cr, f, x, 64, bw, bc_tr(m, "K\xC3\xBC" "hlmittel", "Coolant"), v, "\xC2\xB0" "C", (m->shown[V_ENGINE_TEMP] - 40) / 90,
                  kCyan, m->shown[V_ENGINE_TEMP] > 110 ? kRed : kGreen, bc_known(m, V_ENGINE_TEMP, now));
    }
    fmt(m, v, V_OIL_TEMP, 0, now);
    if (!electric)
        level_bar(cr, f, x, 108, bw, bc_tr(m, "\xC3\x96l", "Oil"), v, "\xC2\xB0" "C", (m->shown[V_OIL_TEMP] - 40) / 110, kCyan,
                  m->shown[V_OIL_TEMP] > 130 ? kRed : kAmber, bc_known(m, V_OIL_TEMP, now));
    else {
        fmt(m, v, V_RPM, 0, now);
        level_bar(cr, f, x, 108, bw, bc_tr(m, "Motordrehzahl", "Motor speed"), v, "1/min", m->shown[V_RPM] / 14000, kCyan,
                  kCyan, bc_known(m, V_RPM, now));
    }
    fmt(m, v, V_PEDAL, 0, now);
    level_bar(cr, f, x, 152, bw, bc_tr(m, "Fahrpedal", "Accelerator"), v, "%", m->shown[V_PEDAL] / 100, kGreen, kCyan,
              bc_known(m, V_PEDAL, now));
    if (!electric) {
        fmt(m, v, V_TORQUE, 0, now);
        level_bar(cr, f, x, 196, bw, bc_tr(m, "Drehmoment", "Torque"), v, "Nm", m->shown[V_TORQUE] / 350, kGreen, kCyan,
                  bc_known(m, V_TORQUE, now));
    } else {
        fmt(m, v, V_SPEED, 0, now);
        level_bar(cr, f, x, 196, bw, bc_tr(m, "Tempo", "Speed"), v, "km/h", m->shown[V_SPEED] / 160, kGreen, kCyan,
                  bc_known(m, V_SPEED, now));
    }
    // bottom: four tiles
    const double ty = 254, th = h - ty - 22, tw = (w - 44 - 3 * 10) / 4;
    const char* labels[4] = {bc_tr(m, "Au\xC3\x9F" "en", "Outside"), bc_tr(m, "Innen", "Inside"),
                             bc_tr(m, "H\xC3\xB6he", "Altitude"), bc_tr(m, "Richtung", "Heading")};
    for (int i = 0; i < 4; ++i) {
        const double tx = 22 + i * (tw + 10);
        tile(cr, tx, ty, tw, th);
        caption(cr, f, tx + tw / 2, ty + 24, labels[i], CENTER, kSoft);
        if (i == 3) {
            compass(cr, f, m, tx + tw / 2, ty + th / 2 + 14, 30, now);
            continue;
        }
        const int id = i == 0 ? V_EXT_TEMP : i == 1 ? V_INT_TEMP : V_ALTITUDE;
        fmt(m, v, id, i < 2 ? 1 : 0, now);
        value_unit(cr, f, 26, tx + tw / 2, ty + th / 2 + 24, v, i < 2 ? "\xC2\xB0" "C" : "m", CENTER, kText,
                   bc_known(m, id, now));
    }
    if (bc_known(m, V_HEADING, now)) {
        bc_fmt(v, 24, m->shown[V_HEADING], 0, 1, m->german);
        snprintf(s, sizeof(s), "%s %s\xC2\xB0", heading_name(m, m->shown[V_HEADING]), v);
        text(cr, f->bold, 11, 22 + 3 * (tw + 10) + tw / 2, ty + th - 8, s, CENTER, kSoft, 1);
    }
}

void bc_draw_panel(cairo_t* cr, const BcModel* m, const BcFonts* f, int page, int w, int h, double now) {
    theme(m);
    cairo_save(cr);
    cairo_set_operator(cr, BC_CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, BC_CAIRO_OPERATOR_OVER);
    card(cr, 0, 0, w, h, 20);
    switch (page) {
    case PAGE_ENERGY: page_energy(cr, f, m, w, h, now); break;
    case PAGE_TRIP: page_trip(cr, f, m, w, h, now); break;
    case PAGE_DRIVE: page_drive(cr, f, m, w, h, now); break;
    default: page_overview(cr, f, m, w, h, now); break;
    }
    cairo_restore(cr);
}

// ---- the live view --------------------------------------------------------------------------------------------------
void bc_draw_full(cairo_t* cr, const BcModel* m, const BcFonts* f, int w, int h, double now) {
    theme(m);
    cairo_save(cr);
    cairo_set_operator(cr, BC_CAIRO_OPERATOR_SOURCE);
    // a full, opaque backdrop: deep teal with the iDrive's soft light from the middle
    cairo_pattern_t* bg = cairo_pattern_create_radial(w / 2.0, h * 0.55, 20, w / 2.0, h * 0.55, w * 0.62);
    cairo_pattern_add_color_stop_rgba(bg, 0, kFullInner.r, kFullInner.g, kFullInner.b, 1);
    cairo_pattern_add_color_stop_rgba(bg, 1, kFullOuter.r, kFullOuter.g, kFullOuter.b, 1);
    cairo_set_source(cr, bg);
    cairo_paint(cr);
    cairo_pattern_destroy(bg);
    cairo_set_operator(cr, BC_CAIRO_OPERATOR_OVER);
    const int electric = bc_electric(m, now);
    char v[24], s[48];

    // centre: speed, and above it the driving mode as the iDrive names it
    const double cx = w / 2.0, cy = h * 0.53;
    speed_gauge(cr, f, m, cx, cy, 168, 16, 104, now);
    const char* modeName = bc_fes_name(m);
    if (modeName) chip(cr, f, cx - (advance(cr, f->bold, 13, modeName) + 34) / 2, 18, modeName, mode_colour(m));
    if (bc_known(m, V_GEAR, now) && !electric) {
        snprintf(s, sizeof(s), "%.0f", m->v[V_GEAR].value);
        text(cr, f->bold, 20, cx, cy - 70, s, CENTER, kCyan, 1);
    }

    // left card: engine speed / torque, pedal, G-meter
    card(cr, 28, 14, 360, h - 28, 22);
    header(cr, f, m, 50, 46, 316, electric ? bc_tr(m, "Antrieb", "Drive") : bc_tr(m, "Motor", "Engine"), now);
    gmeter(cr, f, m, 128, 190, 78, now);
    caption(cr, f, 128, 290, bc_tr(m, "G-Kr\xC3\xA4" "fte", "G-forces"), CENTER, kSoft);
    const double lx = 232, lw = 134;
    if (electric) {
        fmt(m, v, V_TORQUE, 0, now);
        stat(cr, f, lx, 92, bc_tr(m, "Drehmoment", "Torque"), v, "Nm", LEFT, 30, bc_known(m, V_TORQUE, now));
    } else {
        fmt(m, v, V_RPM, 0, now);
        stat(cr, f, lx, 92, bc_tr(m, "Drehzahl", "Engine speed"), v, "1/min", LEFT, 30, bc_known(m, V_RPM, now));
    }
    fmt(m, v, V_PEDAL, 0, now);
    level_bar(cr, f, lx, 170, lw, bc_tr(m, "Fahrpedal", "Pedal"), v, "%", m->shown[V_PEDAL] / 100, kGreen, kCyan,
              bc_known(m, V_PEDAL, now));
    if (electric) {
        fmt(m, v, V_BATTERY_TEMP, 0, now);
        level_bar(cr, f, lx, 222, lw, bc_tr(m, "Akku", "Battery"), v, "\xC2\xB0" "C", (m->shown[V_BATTERY_TEMP] + 10) / 60, kCyan,
                  kGreen, bc_known(m, V_BATTERY_TEMP, now));
    } else {
        fmt(m, v, V_ENGINE_TEMP, 0, now);
        level_bar(cr, f, lx, 222, lw, bc_tr(m, "K\xC3\xBC" "hlmittel", "Coolant"), v, "\xC2\xB0" "C", (m->shown[V_ENGINE_TEMP] - 40) / 90,
                  kCyan, kGreen, bc_known(m, V_ENGINE_TEMP, now));
    }
    const double total = sqrt(m->shown[V_ACC_LAT] * m->shown[V_ACC_LAT] + m->shown[V_ACC_LONG] * m->shown[V_ACC_LONG]);
    bc_fmt(v, 24, total / 9.81, 2, bc_known(m, V_ACC_LAT, now) || bc_known(m, V_ACC_LONG, now), m->german);
    stat(cr, f, lx, 270, bc_tr(m, "Beschleunigung", "Acceleration"), v, "g", LEFT, 26,
         bc_known(m, V_ACC_LAT, now) || bc_known(m, V_ACC_LONG, now));
    sparkline(cr, 50, 318, 316, h - 28 - 318 + 14 - 22, &m->speed, 0, 160, kCyan, kCyan);

    // right card: energy
    card(cr, w - 388, 14, 360, h - 28, 22);
    header(cr, f, m, w - 366, 46, 316,
           electric ? bc_tr(m, "Energie", "Energy") : bc_tr(m, "Tank", "Fuel"), now);
    energy_ring(cr, f, m, w - 290, 172, 70, 13, 44, now);
    const double rx = w - 196;
    fmt(m, v, electric ? V_EV_RANGE : V_FUEL_RANGE, 0, now);
    stat(cr, f, rx, 92, bc_tr(m, "Reichweite", "Range"), v, "km", LEFT, 30,
         bc_known(m, electric ? V_EV_RANGE : V_FUEL_RANGE, now));
    fmt(m, v, V_AVG_CONS, 1, now);
    stat(cr, f, rx, 160, bc_tr(m, "\xC3\x98 Verbrauch", "\xC3\x98 Consumption"), v, electric ? "kWh" : "l", LEFT, 26,
         bc_known(m, V_AVG_CONS, now));
    charge_chip(cr, f, m, rx, 214, now);
    const double km = bc_trip_km(m);
    bc_fmt(v, 24, km, 1, km >= 0, m->german);
    stat(cr, f, w - 366, 270, bc_tr(m, "Strecke", "Distance"), v, "km", LEFT, 26, km >= 0);
    fmt(m, v, V_EXT_TEMP, 1, now);
    stat(cr, f, rx, 270, bc_tr(m, "Au\xC3\x9F" "en", "Outside"), v, "\xC2\xB0" "C", LEFT, 26,
         bc_known(m, V_EXT_TEMP, now));
    sparkline(cr, w - 366, 318, 316, h - 28 - 318 + 14 - 22, &m->consumption, electric ? -20 : 0, electric ? 40 : 20,
              electric ? kGreen : kAmber, kViolet);
    cairo_restore(cr);
}
