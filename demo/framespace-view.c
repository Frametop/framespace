/* framespace-view: a model file (USD, USDZ, glTF or GLB) in a volume of its own in the shared space,
 * the way a visionOS app shows one with Model3D or Entity(named:). It loads the file in its own
 * process (libftspace's models, ftspace_asset.h) and sends what it read to framespace.
 *
 *   framespace-view FILE [--fit METRES] [--seconds S] [--socket NAME]
 *   framespace-view FILE --info
 *
 * --info only loads the file and says what it read. The model shows at its own size, or made smaller to fit 1.5 m; --fit makes its longest side
 * that long instead. A drag turns it about its upright axis. It prints "loaded ..." with what
 * it read, then "placed", "tap ENTITY", "drag begin|change|end" and "closed". */
#define _POSIX_C_SOURCE 200809L
#include "../sdk/Sources/CFTSpaceAsset/include/ftspace_asset.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { SCENE = 1, HOLDER = 1 };   /* the scene, and the entity that sizes and turns the model */

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* the holder: the model scaled by `s` and turned `yaw` about +y, its box's middle at the origin */
static int hold(fts_conn *c, const struct fts_asset_info *in, float s, float yaw) {
    const float cx = (in->lo[0] + in->hi[0]) / 2, cy = (in->lo[1] + in->hi[1]) / 2, cz = (in->lo[2] + in->hi[2]) / 2;
    const float co = cosf(yaw) * s, si = sinf(yaw) * s;
    const float m[12] = {co, 0, si, -(co * cx + si * cz), 0, s, 0, -s * cy, -si, 0, co, -(-si * cx + co * cz)};
    return fts_transform(c, HOLDER, m);
}

int main(int argc, char **argv) {
    const char *file = NULL, *sock = NULL;
    double seconds = 0, fit = 0;
    int info = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--fit") && i + 1 < argc) fit = atof(argv[++i]);
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(argv[i], "--socket") && i + 1 < argc) sock = argv[++i];
        else if (!strcmp(argv[i], "--info")) info = 1;
        else if (argv[i][0] != '-' && !file) file = argv[i];
        else file = NULL, i = argc;
    }
    if (!file) return fprintf(stderr, "usage: framespace-view FILE [--fit METRES] [--seconds S] [--socket NAME] | FILE --info\n"), 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    char err[300];
    fts_asset *a = fts_asset_load(file, err, sizeof err);
    if (!a) return fprintf(stderr, "framespace-view: %s\n", err), 1;
    struct fts_asset_info in;
    fts_asset_info(a, &in);
    float side = 0;
    for (int k = 0; k < 3; ++k) side = fmaxf(side, in.hi[k] - in.lo[k]);
    float s = 1;
    if (fit > 0 && side > 0) s = (float)fit / side;
    else if (side > 1.5f) s = 1.5f / side;
    printf("loaded %u entities, %u meshes, %u materials, %u textures, %u triangles, %.3f x %.3f x %.3f m\n", in.entities, in.meshes, in.materials,
           in.textures, in.triangles, in.hi[0] - in.lo[0], in.hi[1] - in.lo[1], in.hi[2] - in.lo[2]);
    if (info) return fts_asset_free(a), 0;

    const char *slash = strrchr(file, '/');
    fts_conn *c = fts_connect("framespace-view", sock, err, sizeof err);
    if (!c) return fprintf(stderr, "framespace-view: %s\n", err), fts_asset_free(a), 1;
    float size[3];
    for (int k = 0; k < 3; ++k) size[k] = fmaxf((in.hi[k] - in.lo[k]) * s, 0.01f) + 0.02f;
    struct fts_ids ids = {HOLDER + 1, 1, 1, 1};
    const float centre[3] = {(in.lo[0] + in.hi[0]) / 2, (in.lo[1] + in.hi[1]) / 2, (in.lo[2] + in.hi[2]) / 2};
    const float half[3] = {(in.hi[0] - in.lo[0]) / 2, (in.hi[1] - in.lo[1]) / 2, (in.hi[2] - in.lo[2]) / 2};
    if (fts_scene(c, SCENE, FT_VOLUME, size, slash ? slash + 1 : file) || fts_entity(c, HOLDER, SCENE, 0, "holder") || hold(c, &in, s, 0) ||
        !fts_asset_send(c, a, SCENE, HOLDER, &ids) || fts_input(c, HOLDER, FT_IN_TARGET | FT_IN_COLLISION, centre, half) || fts_commit(c)) {
        fprintf(stderr, "framespace-view: the space hung up while the model was being sent\n");
        fts_disconnect(c), fts_asset_free(a);
        return 1;
    }
    fts_asset_free(a);
    printf("built\n");
    const double start = now();
    float yaw = 0, yawFrom = 0;
    int status = 0;
    for (;;) {
        if (seconds > 0 && now() - start >= seconds) break;
        struct fts_message msg;
        const int got = fts_next(c, &msg, 100);
        if (got < 0) {
            fprintf(stderr, "framespace-view: the space hung up\n");
            status = 1;
            break;
        }
        if (got == 0) continue;
        if (msg.type == FT_EV_PLACED) {
            printf("placed\n");
        } else if (msg.type == FT_EV_CLOSED) {
            printf("closed\n");
            break;
        } else if (msg.type == FT_EV_ERROR) {
            fprintf(stderr, "framespace-view: %s\n", msg.u.error.text);
            status = 1;
            break;
        } else if (msg.type == FT_EV_EVENT) {
            const struct ft_ev_event *e = &msg.u.event;
            if (e->kind == FT_TAP) {
                printf("tap %u\n", e->entity);
            } else if (e->kind <= FT_DRAG_END) {
                static const char *const names[] = {"", "", "begin", "change", "end"};
                printf("drag %s\n", names[e->kind]);
                if (e->kind == FT_DRAG_BEGIN) yawFrom = yaw;
                yaw = yawFrom + e->translation[0] * 6.0f;   /* a hand's width turns it about half way */
                if (hold(c, &in, s, yaw) || fts_commit(c)) {
                    fprintf(stderr, "framespace-view: the space hung up\n");
                    status = 1;
                    break;
                }
            }
        }
    }
    fts_disconnect(c);
    return status;
}
