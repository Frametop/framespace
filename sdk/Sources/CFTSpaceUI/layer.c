/* 2D layers, drawn with Cairo and Pango, shown on quads (ftspace_ui.h). */
#include "ftspace_ui.h"

#include <pango/pangocairo.h>

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846

struct ftui_layer {
    fts_conn *c;
    uint32_t id;
    float w, h;                 /* points */
    int pw, ph;                 /* pixels */
    cairo_surface_t *surface;
    uint8_t *rgba;              /* what goes to framespace: straight alpha, top row first */
    int shown;                  /* the picture up: 0 (N), 1 (N | FTUI_ALT), -1 none */
    uint64_t shownAt;           /* fts_commits when it was sent */
};

ftui_layer *ftui_layer_new(fts_conn *c, uint32_t id, uint32_t scene, uint32_t parent, float w, float h, float scale) {
    if (scale <= 0) scale = FTUI_SCALE;
    const float pw = ceilf(w * scale), ph = ceilf(h * scale);
    if (!c || !id || (id & FTUI_ALT) || !(w > 0) || !(h > 0) || !(scale <= 16) || !(pw <= FT_MAX_TEXTURE_SIDE) || !(ph <= FT_MAX_TEXTURE_SIDE)) {
        errno = EINVAL;
        return NULL;
    }
    ftui_layer *l = calloc(1, sizeof *l);
    if (!l) return NULL;
    l->c = c, l->id = id, l->w = w, l->h = h, l->pw = (int)pw, l->ph = (int)ph, l->shown = -1;
    l->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, l->pw, l->ph);
    l->rgba = malloc((size_t)l->pw * (size_t)l->ph * 4);
    struct fts_shape quad;
    int err = !l->rgba || cairo_surface_status(l->surface) != CAIRO_STATUS_SUCCESS || fts_shape_plane_upright(&quad, w / 1000, h / 1000);
    if (!err) {
        err = fts_send_shape(c, id, &quad) || fts_entity(c, id, scene, parent, "layer");
        fts_shape_free(&quad);
    }
    if (err) {
        const int e = errno ? errno : ENOMEM;
        ftui_layer_free(l);
        errno = e;
        return NULL;
    }
    return l;
}

void ftui_layer_free(ftui_layer *l) {
    if (!l) return;
    if (l->surface) cairo_surface_destroy(l->surface);
    free(l->rgba);
    free(l);
}

int ftui_layer_gone(ftui_layer *l) {
    if (!l) return 0;
    int err = fts_entity_gone(l->c, l->id) || fts_free(l->c, FT_FREE_MESH, l->id);
    if (!err && l->shown >= 0) {
        const uint32_t id = l->shown ? (l->id | FTUI_ALT) : l->id;
        err = fts_free(l->c, FT_FREE_MATERIAL, id) || fts_free(l->c, FT_FREE_TEXTURE, id);
    }
    const int e = errno;
    ftui_layer_free(l);
    errno = e;
    return err ? -1 : 0;
}

int ftui_layer_place(ftui_layer *l, float x, float y, float z) {
    const float m[12] = {1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z};
    return fts_transform(l->c, l->id, m);
}

int ftui_layer_input(ftui_layer *l, uint32_t flags) {
    const float centre[3] = {0, 0, 0}, half[3] = {l->w / 2000, l->h / 2000, 0.001f};
    return fts_input(l->c, l->id, flags, centre, half);
}

cairo_t *ftui_layer_draw(ftui_layer *l) {
    cairo_t *cr = cairo_create(l->surface);
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_scale(cr, (double)l->pw / l->w, (double)l->ph / l->h);
    return cr;
}

/* Clear pixels take the colour of the ink nearest along their row (and, on a row with none, the
   row above or below), still clear: shown smaller or between pixels, ink mixes with them, and
   black ones would darken its edges. */
static void bleed(uint8_t *rgba, int w, int h) {
    const size_t stride = (size_t)w * 4;
    int first = -1;
    for (int y = 0; y < h; ++y) {
        uint8_t *row = rgba + (size_t)y * stride;
        int ink = -1;
        for (int x = 0; x < w; ++x) {
            if (row[x * 4 + 3]) {
                if (ink < 0)
                    for (int back = 0; back < x; ++back) memcpy(row + back * 4, row + x * 4, 3);
                ink = x;
            } else if (ink >= 0) {
                memcpy(row + x * 4, row + ink * 4, 3);
            }
        }
        if (ink < 0 && first < 0) continue;
        if (ink < 0) {
            memcpy(row, row - stride, stride);
            for (int x = 0; x < w; ++x) row[x * 4 + 3] = 0;
        } else if (first < 0) {
            first = y;
            for (int up = 0; up < y; ++up) {
                uint8_t *above = rgba + (size_t)up * stride;
                memcpy(above, row, stride);
                for (int x = 0; x < w; ++x) above[x * 4 + 3] = 0;
            }
        }
    }
}

static int show(ftui_layer *l, cairo_t *cr, uint32_t hint) {
    cairo_destroy(cr);
    if (l->shown >= 0 && fts_commits(l->c) == l->shownAt) {
        errno = EBUSY;
        return -1;
    }
    cairo_surface_flush(l->surface);
    /* Cairo's ARGB32 is premultiplied, in native-endian 32-bit words; framespace takes straight RGBA bytes */
    const uint8_t *src = cairo_image_surface_get_data(l->surface);
    const int stride = cairo_image_surface_get_stride(l->surface);
    for (int y = 0; y < l->ph; ++y) {
        const uint32_t *row = (const uint32_t *)(src + (size_t)y * (size_t)stride);
        uint8_t *out = l->rgba + (size_t)y * (size_t)l->pw * 4;
        for (int x = 0; x < l->pw; ++x) {
            const uint32_t p = row[x];
            const uint32_t a = p >> 24, r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            if (a == 0) {
                out[0] = out[1] = out[2] = out[3] = 0;
            } else {
                out[0] = (uint8_t)((r * 255 + a / 2) / a), out[1] = (uint8_t)((g * 255 + a / 2) / a), out[2] = (uint8_t)((b * 255 + a / 2) / a);
                out[3] = (uint8_t)a;
            }
            out += 4;
        }
    }
    bleed(l->rgba, l->pw, l->ph);
    const int next = l->shown == 0 ? 1 : 0;
    const uint32_t id = next ? (l->id | FTUI_ALT) : l->id;
    struct ft_material m;
    fts_material_default(&m, id);
    m.flags = FT_MAT_UNLIT | FT_MAT_BLEND | hint;
    m.base_tex = id;
    if (fts_texture(l->c, id, (uint32_t)l->pw, (uint32_t)l->ph, FT_RGBA8_SRGB, l->rgba) || fts_material(l->c, &m) || fts_model(l->c, l->id, l->id, 1, &id))
        return -1;
    if (l->shown >= 0) {
        const uint32_t old = l->shown ? (l->id | FTUI_ALT) : l->id;
        if (fts_free(l->c, FT_FREE_MATERIAL, old) || fts_free(l->c, FT_FREE_TEXTURE, old)) return -1;
    }
    l->shown = next, l->shownAt = fts_commits(l->c);
    return 0;
}

int ftui_layer_show(ftui_layer *l, cairo_t *cr) { return show(l, cr, 0); }
int ftui_layer_show_text(ftui_layer *l, cairo_t *cr) { return show(l, cr, FT_MAT_TEXT); }

int ftui_layer_point(const ftui_layer *l, const float local[3], float *x, float *y) {
    *x = local[0] * 1000 + l->w / 2;
    *y = l->h / 2 - local[1] * 1000;
    return *x >= 0 && *x <= l->w && *y >= 0 && *y <= l->h;
}

float ftui_layer_width(const ftui_layer *l) { return l->w; }
float ftui_layer_height(const ftui_layer *l) { return l->h; }

static PangoLayout *Layout(cairo_t *cr, const char *utf8, const char *font, double size, double width) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *d = pango_font_description_from_string(font ? font : "Sans");
    pango_font_description_set_absolute_size(d, size * PANGO_SCALE);
    pango_layout_set_font_description(layout, d);
    pango_font_description_free(d);
    if (width > 0) pango_layout_set_width(layout, (int)(width * PANGO_SCALE)), pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_text(layout, utf8, -1);
    return layout;
}

void ftui_text(cairo_t *cr, double x, double y, double width, const char *utf8, const char *font, double size, const double rgba[4], int align) {
    PangoLayout *layout = Layout(cr, utf8, font, size, width);
    pango_layout_set_alignment(layout, align == FTUI_CENTER ? PANGO_ALIGN_CENTER : align == FTUI_RIGHT ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT);
    cairo_save(cr);
    cairo_set_source_rgba(cr, rgba[0], rgba[1], rgba[2], rgba[3]);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
    g_object_unref(layout);
}

void ftui_text_size(cairo_t *cr, const char *utf8, const char *font, double size, double width, double *w, double *h) {
    PangoLayout *layout = Layout(cr, utf8, font, size, width);
    int pw = 0, ph = 0;
    pango_layout_get_size(layout, &pw, &ph);
    *w = (double)pw / PANGO_SCALE, *h = (double)ph / PANGO_SCALE;
    g_object_unref(layout);
}

void ftui_rounded(cairo_t *cr, double x, double y, double w, double h, double r) {
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, PI / 2, PI);
    cairo_arc(cr, x + r, y + r, r, PI, 3 * PI / 2);
    cairo_close_path(cr);
}
