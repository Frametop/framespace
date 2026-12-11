/* A window in the shared space, through libftspace_ui (runtime/README.md, "Windows"): a title and
 * some text drawn with Pango on the window's layer, a button on a layer of its own standing 12 mm
 * out of the glass, and a 3D ball standing out further, as a visionOS window's SwiftUI views and
 * a Model3D would. Tapping the button counts on the window's layer. framespace draws the glass.
 *
 * framespace-window [--seconds S] [--socket NAME]: prints "placed" when the window is up,
 * "tap button N X Y" for each tap (N so far; X Y where, in points on the button), and "closed". */
#include "ftspace_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { SCENE = 1 };
enum { BALL = 10, WINDOW = 100, BUTTON = 101 };    /* entities: the layers' ids are theirs too */
enum { M_BALL = 1 };
enum { MAT_BALL = 1 };

#define W 560.0f   /* the window, points */
#define H 360.0f
#define DEPTH 0.12f

static const double WHITE[4] = {1, 1, 1, 1}, DIM[4] = {1, 1, 1, 0.7};

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int draw_window(ftui_layer *l, int taps) {
    cairo_t *cr = ftui_layer_draw(l);
    ftui_text(cr, 32, 28, W - 64, "Hello, Frame", "Sans Bold", 34, WHITE, FTUI_LEFT);
    ftui_text(cr, 32, 84, W - 220, "A window from a Linux build: its text drawn in the app with Pango, its glass by framespace.", "Sans", 18, DIM,
              FTUI_LEFT);
    char line[64];
    snprintf(line, sizeof line, taps == 1 ? "Tapped once" : "Tapped %d times", taps);
    ftui_text(cr, 32, 180, W - 64, taps ? line : "Not tapped yet", "Sans", 22, WHITE, FTUI_LEFT);
    return ftui_layer_show(l, cr);
}

static int draw_button(ftui_layer *l) {
    cairo_t *cr = ftui_layer_draw(l);
    ftui_rounded(cr, 0, 0, ftui_layer_width(l), ftui_layer_height(l), ftui_layer_height(l) / 2);
    cairo_set_source_rgba(cr, 0.04, 0.45, 0.95, 1);
    cairo_fill(cr);
    double tw, th;
    ftui_text_size(cr, "Tap me", "Sans Bold", 22, 0, &tw, &th);
    ftui_text(cr, 0, (ftui_layer_height(l) - th) / 2, ftui_layer_width(l), "Tap me", "Sans Bold", 22, WHITE, FTUI_CENTER);
    return ftui_layer_show(l, cr);
}

int main(int argc, char **argv) {
    double seconds = 0;
    const char *sock = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(argv[i], "--socket") && i + 1 < argc) sock = argv[++i];
        else return fprintf(stderr, "usage: framespace-window [--seconds S] [--socket NAME]\n"), 2;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    char err[200];
    fts_conn *c = fts_connect("framespace-window", sock, err, sizeof err);
    if (!c) return fprintf(stderr, "framespace-window: %s\n", err), 1;

    const float size[3] = {W / 1000, H / 1000, DEPTH}, back = -DEPTH / 2;
    struct fts_shape ball;
    struct ft_material m;
    fts_material_default(&m, MAT_BALL);
    m.base[0] = 0.9f, m.base[1] = 0.35f, m.base[2] = 0.05f, m.roughness = 0.35f;
    const uint32_t mat = MAT_BALL;
    const float ballAt[12] = {1, 0, 0, 0.19f, 0, 1, 0, 0.07f, 0, 0, 1, back + 0.05f};
    int bad = fts_scene(c, SCENE, FT_WINDOW, size, "Hello") || fts_shape_sphere(&ball, 0.04f, 32);
    if (!bad) bad = fts_send_shape(c, M_BALL, &ball), fts_shape_free(&ball);
    bad = bad || fts_material(c, &m) || fts_entity(c, BALL, SCENE, 0, "ball") || fts_model(c, BALL, M_BALL, 1, &mat) || fts_transform(c, BALL, ballAt);
    ftui_layer *window = bad ? NULL : ftui_layer_new(c, WINDOW, SCENE, 0, W, H, 0);
    ftui_layer *button = window ? ftui_layer_new(c, BUTTON, SCENE, 0, 200, 60, 0) : NULL;
    int taps = 0;
    bad = !button || ftui_layer_place(window, 0, 0, back + 0.002f) || draw_window(window, taps) ||
          ftui_layer_place(button, -(W / 2 - 32 - 100) / 1000, -(H / 2 - 40 - 30) / 1000, back + 0.014f) ||
          ftui_layer_input(button, FT_IN_TARGET | FT_IN_HOVER | FT_IN_COLLISION) || draw_button(button) || fts_commit(c);
    if (bad) return fprintf(stderr, "framespace-window: the space hung up while it was being built\n"), 1;
    printf("built\n");

    const double start = now();
    int status = 0;
    for (;;) {
        if (seconds > 0 && now() - start >= seconds) break;
        struct fts_message msg;
        const int got = fts_next(c, &msg, 100);
        if (got < 0) {
            fprintf(stderr, "framespace-window: the space hung up\n");
            status = 1;
            break;
        }
        if (got > 0 && msg.type == FT_EV_PLACED) {
            printf("placed\n");
        } else if (got > 0 && msg.type == FT_EV_CLOSED) {
            printf("closed\n");
            break;
        } else if (got > 0 && msg.type == FT_EV_ERROR) {
            fprintf(stderr, "framespace-window: %s\n", msg.u.error.text);
            status = 1;
            break;
        } else if (got > 0 && msg.type == FT_EV_EVENT && msg.u.event.kind == FT_TAP && msg.u.event.entity == BUTTON) {
            float x, y;
            ftui_layer_point(button, msg.u.event.local, &x, &y);
            printf("tap button %d %.0f %.0f\n", ++taps, x, y);
            if (draw_window(window, taps) || fts_commit(c)) {
                fprintf(stderr, "framespace-window: the space hung up\n");
                status = 1;
                break;
            }
        }
    }
    ftui_layer_free(button);
    ftui_layer_free(window);
    fts_disconnect(c);
    return status;
}
