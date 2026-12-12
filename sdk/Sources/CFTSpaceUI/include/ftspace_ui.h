/* libftspace_ui: 2D layers for windows (DESIGN.md, "Windows"). A layer is a flat picture
 * the app draws with Cairo and Pango, which framespace shows as a texture on a quad in a scene, at
 * whatever depth the app puts it: the way a visionOS window's SwiftUI views sit on its glass, and
 * stand out of it with .offset(z:). framespace draws each window's glass behind its layers.
 *
 * Sizes are in points, and a point is a millimetre in the room, about as visionOS has it at a
 * window's usual distance. Drawing is in points from the layer's top left, y down, as SwiftUI
 * lays out. Each layer is one entity with its own input target and hover highlight, so a button
 * that lights up on its own is a layer of its own, in front of the one behind it.
 *
 * A layer with id N takes entity N, mesh N, and textures and materials N and N | FTUI_ALT: keep
 * the app's own ids clear of those. Not thread-safe, as libftspace. */
#ifndef FTSPACE_UI_H
#define FTSPACE_UI_H

#include "ftspace.h"

#include <cairo.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FTUI_ALT 0x40000000u    /* a layer's second texture and material: N | FTUI_ALT */
#define FTUI_SCALE 1.5f         /* pixels a point when none is given: sharp at a metre on the Frame */

typedef struct ftui_layer ftui_layer;

/* A layer `w` x `h` points, entity `id` in `scene` under `parent` (0: the scene's root), its
 * middle at its parent's origin, facing +z, drawn `scale` pixels a point (0: FTUI_SCALE). Sends
 * its entity and mesh. NULL with errno set (EINVAL for a size out of range, or ids that collide
 * with FTUI_ALT). */
ftui_layer *ftui_layer_new(fts_conn *c, uint32_t id, uint32_t scene, uint32_t parent, float w, float h, float scale);
/* Frees what the layer holds in the app; what it sent stays until fts_entity_gone and fts_free. */
void ftui_layer_free(ftui_layer *l);
/* Takes the layer out of the space (its entity, mesh, texture and material, at the next commit)
 * and frees it. 0, or -1 with errno set when a send failed (it's freed either way). */
int ftui_layer_gone(ftui_layer *l);

/* Its middle at (x, y, z) metres in its parent's space. */
int ftui_layer_place(ftui_layer *l, float x, float y, float z);
/* Takes taps and drags over the whole layer (FT_IN_... flags; a thin box, 2 mm deep). */
int ftui_layer_input(ftui_layer *l, uint32_t flags);

/* A Cairo context on a clear picture of the layer, in points from its top left, y down. */
cairo_t *ftui_layer_draw(ftui_layer *l);
/* The picture drawn on `cr` goes to framespace (and `cr` is destroyed), showing at the next commit
 * in place of the one before. -1 with EBUSY when no commit came since the last one: commit
 * between two pictures of one layer. */
int ftui_layer_show(ftui_layer *l, cairo_t *cr);
/* As above, for a layer with text and no images. The hint lasts one picture. */
int ftui_layer_show_text(ftui_layer *l, cairo_t *cr);

/* Where an event's `local` (FT_EV_EVENT, in the layer's space) is on the layer, in points from
 * its top left. 1 when it's on the layer, 0 when it's outside it. */
int ftui_layer_point(const ftui_layer *l, const float local[3], float *x, float *y);

float ftui_layer_width(const ftui_layer *l);    /* points */
float ftui_layer_height(const ftui_layer *l);

/* ---- drawing helpers, on a layer's context ---- */

enum ftui_align { FTUI_LEFT = 0, FTUI_CENTER = 1, FTUI_RIGHT = 2 };

/* Text in `font` (a Pango description such as "Sans Bold"; NULL: "Sans") at `size` points, its
 * top left at (x, y), wrapped at `width` points (0: one line), in `rgba` (sRGB, 0 to 1). */
void ftui_text(cairo_t *cr, double x, double y, double width, const char *utf8, const char *font, double size, const double rgba[4], int align);
/* How big that text would be, in points. */
void ftui_text_size(cairo_t *cr, const char *utf8, const char *font, double size, double width, double *w, double *h);
/* A rounded rectangle's path, corners `r` points. */
void ftui_rounded(cairo_t *cr, double x, double y, double w, double h, double r);

#ifdef __cplusplus
}
#endif

#endif
