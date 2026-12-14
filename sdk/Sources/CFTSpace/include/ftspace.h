/* libftspace: an app's side of framespace's protocol (ftspace_proto.h). One connection is one app.
 * Every call sends one message and returns 0, or -1 with errno set (EPIPE: framespace hung up;
 * read the reason with ft_next). Nothing shows until ft_commit. Not thread-safe: one thread
 * talks on a connection at a time. */
#ifndef FTSPACE_H
#define FTSPACE_H

#include "ftspace_proto.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fts_conn fts_conn;

/* Connects as the app called `app` to framespace at the abstract socket `socket_name` (NULL:
 * FRAMESPACE_SOCKET, or $FRAMESPACE_SOCKET when it's set), and waits up to 2 s for the welcome.
 * NULL with a reason in `err` when it can't. */
fts_conn *fts_connect(const char *app, const char *socket_name, char *err, size_t err_size);
/* The same over a socket already connected (the tests' socket pair). */
fts_conn *fts_adopt(int fd, const char *app, char *err, size_t err_size);
/* Hangs up and frees `c`. Not fts_close: glibc's <fts.h> has that name, and an app's own
 * definition would take Foundation's directory walks (ftspace.c includes <fts.h> to keep it so). */
void fts_disconnect(fts_conn *c);
int fts_fd(const fts_conn *c);   /* readable when fts_next has something */

int fts_scene(fts_conn *c, uint32_t id, uint32_t kind, const float size[3], const char *title);
int fts_scene_size(fts_conn *c, uint32_t id, const float size[3]);
int fts_scene_gone(fts_conn *c, uint32_t id);

/* `nrm` and `uv` may be NULL (zeros go). `parts` NULL: one part of every index, slot 0. */
int fts_mesh(fts_conn *c, uint32_t id, uint32_t vertices, const float *pos, const float *nrm, const float *uv, uint32_t indices,
            const uint32_t *idx, uint32_t nparts, const struct ft_part *parts);
int fts_texture(fts_conn *c, uint32_t id, uint32_t width, uint32_t height, uint32_t format, const uint8_t *rgba);
int fts_material(fts_conn *c, const struct ft_material *m);
/* A material with these values and no textures: white, roughness 0.6, cut-off 0.5. */
void fts_material_default(struct ft_material *m, uint32_t id);
int fts_free(fts_conn *c, uint32_t kind, uint32_t id);

int fts_entity(fts_conn *c, uint32_t id, uint32_t scene, uint32_t parent, const char *name);
int fts_entity_gone(fts_conn *c, uint32_t id);
int fts_transform(fts_conn *c, uint32_t id, const float m[12]);
int fts_model(fts_conn *c, uint32_t id, uint32_t mesh, uint32_t count, const uint32_t *materials);
int fts_input(fts_conn *c, uint32_t id, uint32_t flags, const float centre[3], const float half[3]);
int fts_enabled(fts_conn *c, uint32_t id, int on);
int fts_opacity(fts_conn *c, uint32_t id, float opacity);
int fts_drag_poses(fts_conn *c); /* no-op with an older server */
int fts_hands_stop(fts_conn *c, int on);  /* drawn hands stop at this app's things (on, the default) or not; no-op with an older server */
int fts_watch_activity(fts_conn *c);  /* no-op with an older server */
int fts_track(fts_conn *c, uint32_t flags);
int fts_commit(fts_conn *c);
uint64_t fts_commits(const fts_conn *c);   /* how many commits were sent: a library on top can tell one came */

/* What the server said. */
struct fts_message {
    uint16_t type;   /* FT_EV_... */
    union {
        struct ft_ev_welcome welcome;
        struct ft_ev_placed placed;
        struct ft_ev_event event;
        struct ft_id closed;
        struct ft_ev_error error;
        struct ft_ev_tracked tracked;
        struct ft_ev_activity activity;
    } u;
};

/* The next message, waiting up to `timeout_ms` (0: not at all, -1: for ever). 1: one is in
 * `out`; 0: none came; -1: the server hung up or the connection broke. */
int fts_next(fts_conn *c, struct fts_message *out, int timeout_ms);

/* ---- shapes (RealityKit's MeshResource.generate...): one part, slot 0, counter-clockwise
 * seen from outside. Free with fts_shape_free. ---- */
struct fts_shape {
    uint32_t vertices, indices;
    float *pos, *nrm, *uv;
    uint32_t *idx;
};
void fts_shape_free(struct fts_shape *s);
int fts_shape_box(struct fts_shape *s, float w, float h, float d);
int fts_shape_sphere(struct fts_shape *s, float radius, int segments);
int fts_shape_plane(struct fts_shape *s, float w, float d);            /* level, facing +y */
int fts_shape_plane_upright(struct fts_shape *s, float w, float h);    /* facing +z */
int fts_shape_cylinder(struct fts_shape *s, float height, float radius, int segments);
int fts_shape_cone(struct fts_shape *s, float height, float radius, int segments);
int fts_send_shape(fts_conn *c, uint32_t mesh, const struct fts_shape *s);

#ifdef __cplusplus
}
#endif

#endif
