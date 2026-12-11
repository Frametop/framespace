/* framespace-demo: an app in the shared space, written against the apps' C library (sdk),
 * the way a small RealityKit app would be. One volume, 0.6 m wide, holding a textured base, a
 * cube that turns, a ball that changes colour when tapped, and a cone that follows a drag.
 *
 *   framespace-demo [--still] [--seconds S] [--socket NAME]
 *
 * --still: the cube doesn't turn (one commit, for pictures and tests). It prints what it is
 * told: "placed", "tap ENTITY", "drag ENTITY begin|change|end", "closed". */
#define _POSIX_C_SOURCE 200809L
#include "../sdk/Sources/CFTSpace/include/ftspace.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { SCENE = 1, BASE = 10, CUBE, BALL, CONE };            /* entities */
enum { M_BASE = 1, M_CUBE, M_BALL, M_CONE };               /* meshes */
enum { T_CHECKER = 1 };                                    /* textures */
enum { MAT_BASE = 1, MAT_CUBE, MAT_BALL, MAT_BALL_TAPPED, MAT_CONE };

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* a 3x4 row-major transform: turned `yaw` radians about +y, at (x, y, z) */
static void at(float m[12], float yaw, float x, float y, float z) {
    const float c = cosf(yaw), s = sinf(yaw);
    const float r[12] = {c, 0, s, x, 0, 1, 0, y, -s, 0, c, z};
    memcpy(m, r, sizeof r);
}

static int shape(fts_conn *c, uint32_t mesh, int ok, struct fts_shape *s) {
    if (!ok) return -1;
    const int r = fts_send_shape(c, mesh, s);
    fts_shape_free(s);
    return r;
}

/* colours are linear, as the protocol takes them */
static int material(fts_conn *c, uint32_t id, float r, float g, float b, float metallic, float roughness, uint32_t tex) {
    struct ft_material m;
    fts_material_default(&m, id);
    m.base[0] = r, m.base[1] = g, m.base[2] = b;
    m.metallic = metallic, m.roughness = roughness, m.base_tex = tex;
    return fts_material(c, &m);
}

static int put(fts_conn *c, uint32_t id, const char *name, uint32_t mesh, uint32_t mat, float x, float y, float z) {
    float m[12];
    at(m, 0, x, y, z);
    return fts_entity(c, id, SCENE, 0, name) || fts_model(c, id, mesh, 1, &mat) || fts_transform(c, id, m);
}

static int build(fts_conn *c) {
    static uint8_t checker[64 * 64 * 4];
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            const uint8_t v = ((x / 8 + y / 8) & 1) ? 230 : 90;
            uint8_t *p = checker + (y * 64 + x) * 4;
            p[0] = v, p[1] = v, p[2] = (uint8_t)(v + 20 > 255 ? 255 : v + 20), p[3] = 255;
        }
    struct fts_shape s;
    const float size[3] = {0.6f, 0.4f, 0.4f};
    const float half[3] = {0.07f, 0.07f, 0.07f};
    const float centre[3] = {0, 0, 0};
    if (fts_scene(c, SCENE, FT_VOLUME, size, "Demo") || fts_texture(c, T_CHECKER, 64, 64, FT_RGBA8_SRGB, checker) ||
        shape(c, M_BASE, !fts_shape_box(&s, 0.56f, 0.02f, 0.36f), &s) || shape(c, M_CUBE, !fts_shape_box(&s, 0.12f, 0.12f, 0.12f), &s) ||
        shape(c, M_BALL, !fts_shape_sphere(&s, 0.07f, 32), &s) || shape(c, M_CONE, !fts_shape_cone(&s, 0.16f, 0.07f, 32), &s) ||
        material(c, MAT_BASE, 1, 1, 1, 0, 0.9f, T_CHECKER) || material(c, MAT_CUBE, 0.03f, 0.17f, 0.87f, 0, 0.4f, 0) ||
        material(c, MAT_BALL, 0.9f, 0.9f, 0.92f, 1, 0.25f, 0) || material(c, MAT_BALL_TAPPED, 0.9f, 0.5f, 0.03f, 1, 0.25f, 0) ||
        material(c, MAT_CONE, 0.05f, 0.6f, 0.1f, 0, 0.6f, 0))
        return -1;
    if (put(c, BASE, "base", M_BASE, MAT_BASE, 0, -0.19f, 0) || put(c, CUBE, "cube", M_CUBE, MAT_CUBE, -0.18f, -0.11f, 0) ||
        put(c, BALL, "ball", M_BALL, MAT_BALL, 0, -0.11f, 0) || put(c, CONE, "cone", M_CONE, MAT_CONE, 0.18f, -0.1f, 0))
        return -1;
    /* the ball and the cone take taps and drags, the way InputTargetComponent + CollisionComponent do */
    const float coneHalf[3] = {0.07f, 0.08f, 0.07f};
    if (fts_input(c, BALL, FT_IN_TARGET | FT_IN_HOVER | FT_IN_COLLISION, centre, half) ||
        fts_input(c, CONE, FT_IN_TARGET | FT_IN_HOVER | FT_IN_COLLISION, centre, coneHalf))
        return -1;
    return fts_commit(c);
}

int main(int argc, char **argv) {
    int still = 0;
    double seconds = 0;
    const char *sock = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--still")) still = 1;
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(argv[i], "--socket") && i + 1 < argc) sock = argv[++i];
        else return fprintf(stderr, "usage: framespace-demo [--still] [--seconds S] [--socket NAME]\n"), 2;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    char err[200];
    fts_conn *c = fts_connect("framespace-demo", sock, err, sizeof err);
    if (!c) return fprintf(stderr, "framespace-demo: %s\n", err), 1;
    if (build(c)) return fprintf(stderr, "framespace-demo: the space hung up while it was being built\n"), fts_disconnect(c), 1;
    printf("built\n");
    const double start = now();
    int tapped = 0, status = 0;
    float coneAt[3] = {0.18f, -0.1f, 0}, dragFrom[3] = {0};
    for (;;) {
        const double t = now() - start;
        if (seconds > 0 && t >= seconds) break;
        struct fts_message msg;
        const int got = fts_next(c, &msg, still ? 100 : 33);
        if (got < 0) {
            fprintf(stderr, "framespace-demo: the space hung up\n");
            status = 1;
            break;
        }
        int changed = 0;
        if (got > 0 && msg.type == FT_EV_PLACED) {
            printf("placed\n");
        } else if (got > 0 && msg.type == FT_EV_CLOSED) {
            printf("closed\n");
            break;
        } else if (got > 0 && msg.type == FT_EV_ERROR) {
            fprintf(stderr, "framespace-demo: %s\n", msg.u.error.text);
            status = 1;
            break;
        } else if (got > 0 && msg.type == FT_EV_EVENT) {
            const struct ft_ev_event *e = &msg.u.event;
            if (e->kind == FT_TAP) {
                printf("tap %u\n", e->entity);
                if (e->entity == BALL) {
                    tapped = !tapped;
                    const uint32_t mat = tapped ? MAT_BALL_TAPPED : MAT_BALL;
                    changed = !fts_model(c, BALL, M_BALL, 1, &mat);
                }
            } else if (e->entity == CONE && e->kind <= FT_DRAG_END) {
                static const char *const names[] = {"", "", "begin", "change", "end"};
                printf("drag %u %s\n", e->entity, names[e->kind]);
                if (e->kind == FT_DRAG_BEGIN) memcpy(dragFrom, coneAt, sizeof dragFrom);
                for (int k = 0; k < 3; ++k) coneAt[k] = dragFrom[k] + e->translation[k];
                float m[12];
                at(m, 0, coneAt[0], coneAt[1], coneAt[2]);
                changed = !fts_transform(c, CONE, m);
            }
        }
        if (!still) {
            float m[12];
            at(m, (float)t, -0.18f, -0.11f, 0);
            changed = !fts_transform(c, CUBE, m) || changed;
        }
        if (changed && fts_commit(c)) {
            fprintf(stderr, "framespace-demo: the space hung up\n");
            status = 1;
            break;
        }
    }
    fts_disconnect(c);
    return status;
}
