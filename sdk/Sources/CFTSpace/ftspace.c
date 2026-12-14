/* libftspace: the connection and its messages (ftspace.h). */
#define _GNU_SOURCE
#include "include/ftspace.h"

#include <errno.h>
#include <stddef.h>
#include <fcntl.h>
#include <fts.h>   /* not used: a function here named like one of glibc's fts(3) won't compile */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

struct fts_conn {
    int fd;
    uint16_t capabilities;
    struct fts_message early[8]; /* what came while waiting for the welcome */
    int nearly;
    uint64_t commits;
};

static int send_msg(fts_conn *c, uint16_t type, const void *body, uint32_t size, int fd) {
    struct ft_head h = {type, 0, size};
    struct iovec iov[2] = {{&h, sizeof h}, {(void *)body, size}};
    struct msghdr m = {0};
    char ctl[CMSG_SPACE(sizeof(int))];
    m.msg_iov = iov;
    m.msg_iovlen = size ? 2 : 1;
    if (fd >= 0) {
        memset(ctl, 0, sizeof ctl);
        m.msg_control = ctl;
        m.msg_controllen = sizeof ctl;
        struct cmsghdr *cm = CMSG_FIRSTHDR(&m);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(cm), &fd, sizeof fd);
    }
    ssize_t n;
    do n = sendmsg(c->fd, &m, MSG_NOSIGNAL);
    while (n < 0 && errno == EINTR);
    return n == (ssize_t)(sizeof h + size) ? 0 : -1;
}

static int read_msg(fts_conn *c, struct fts_message *out, int timeout_ms) {
    struct pollfd p = {c->fd, POLLIN, 0};
    int r;
    do r = poll(&p, 1, timeout_ms);
    while (r < 0 && errno == EINTR);
    if (r == 0) return 0;
    if (r < 0) return -1;
    unsigned char buf[FT_MAX_PACKET];
    ssize_t n;
    do n = recv(c->fd, buf, sizeof buf, MSG_DONTWAIT);
    while (n < 0 && errno == EINTR);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
    if (n <= 0) return -1;
    struct ft_head h;
    if ((size_t)n < sizeof h) return -1;
    memcpy(&h, buf, sizeof h);
    if (h.size != (size_t)n - sizeof h || h.size > sizeof out->u) return -1;
    if (h.type == FT_EV_EVENT && h.size != offsetof(struct ft_ev_event, device) && h.size != sizeof(struct ft_ev_event)) return -1;
    if (h.type == FT_EV_ACTIVITY && h.size != sizeof(struct ft_ev_activity)) return -1;
    if (h.type == FT_EV_WELCOME && h.size != sizeof(struct ft_ev_welcome)) return -1;
    if (h.type == FT_EV_WELCOME) c->capabilities = h.pad;
    memset(out, 0, sizeof *out);
    out->type = h.type;
    memcpy(&out->u, buf + sizeof h, h.size);
    return 1;
}

static void say(char *err, size_t n, const char *what) {
    if (err && n) snprintf(err, n, "%s", what);
}

fts_conn *fts_adopt(int fd, const char *app, char *err, size_t err_size) {
    fts_conn *c = calloc(1, sizeof *c);
    if (!c) return close(fd), say(err, err_size, "out of memory"), NULL;
    c->fd = fd;
    struct ft_hello h = {FT_PROTO_VERSION, {0}};
    snprintf(h.app, sizeof h.app, "%s", app && *app ? app : "App");
    if (send_msg(c, FT_HELLO, &h, sizeof h, -1) != 0) return fts_disconnect(c), say(err, err_size, "framespace hung up"), NULL;
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        struct timespec t1;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        const int left = 2000 - (int)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000);
        struct fts_message m;
        const int r = left > 0 ? read_msg(c, &m, left) : 0;
        if (r <= 0) return fts_disconnect(c), say(err, err_size, r == 0 ? "framespace didn't answer" : "framespace hung up"), NULL;
        if (m.type == FT_EV_WELCOME) {
            if (m.u.welcome.version != FT_PROTO_VERSION)
                return fts_disconnect(c), say(err, err_size, "incompatible framespace protocol version"), NULL;
            return c;
        }
        if (m.type == FT_EV_ERROR) {
            if (err && err_size) snprintf(err, err_size, "framespace: %.*s", (int)sizeof m.u.error.text, m.u.error.text);
            return fts_disconnect(c), NULL;
        }
        if (c->nearly < 8) c->early[c->nearly++] = m;
    }
}

fts_conn *fts_connect(const char *app, const char *socket_name, char *err, size_t err_size) {
    if (!socket_name) socket_name = getenv("FRAMESPACE_SOCKET");
    if (!socket_name || !*socket_name) socket_name = FRAMESPACE_SOCKET;
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    const size_t len = strlen(socket_name);
    if (len + 1 > sizeof a.sun_path) return say(err, err_size, "socket name too long"), NULL;
    memcpy(a.sun_path + 1, socket_name, len);   /* abstract: a NUL first */
    const int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) return say(err, err_size, "no socket"), NULL;
    if (connect(fd, (struct sockaddr *)&a, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + len)) != 0) {
        close(fd);
        if (err && err_size) snprintf(err, err_size, "framespace isn't running (nothing at @%s)", socket_name);
        return NULL;
    }
    return fts_adopt(fd, app, err, err_size);
}

void fts_disconnect(fts_conn *c) {
    if (!c) return;
    close(c->fd);
    free(c);
}

int fts_fd(const fts_conn *c) { return c->fd; }

int fts_next(fts_conn *c, struct fts_message *out, int timeout_ms) {
    if (c->nearly) {
        *out = c->early[0];
        memmove(c->early, c->early + 1, sizeof c->early[0] * (size_t)--c->nearly);
        return 1;
    }
    return read_msg(c, out, timeout_ms);
}

int fts_scene(fts_conn *c, uint32_t id, uint32_t kind, const float size[3], const char *title) {
    struct ft_scene s;
    memset(&s, 0, sizeof s);
    s.id = id, s.kind = kind;
    memcpy(s.size, size, sizeof s.size);
    snprintf(s.title, sizeof s.title, "%s", title ? title : "");
    return send_msg(c, FT_SCENE, &s, sizeof s, -1);
}

int fts_scene_size(fts_conn *c, uint32_t id, const float size[3]) {
    struct ft_scene_size s = {id, {size[0], size[1], size[2]}};
    return send_msg(c, FT_SCENE_SIZE, &s, sizeof s, -1);
}

int fts_scene_gone(fts_conn *c, uint32_t id) {
    struct ft_id s = {id};
    return send_msg(c, FT_SCENE_GONE, &s, sizeof s, -1);
}

/* A memfd with `n` bytes from `parts` of the given sizes, end to end, sealed. */
static int memfd_of(const char *name, const void *const *src, const size_t *sizes, int count) {
    size_t total = 0;
    for (int i = 0; i < count; ++i) total += sizes[i];
    const int fd = memfd_create(name, MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t)total) != 0) return close(fd), -1;
    unsigned char *p = mmap(NULL, total, PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) return close(fd), -1;
    size_t at = 0;
    for (int i = 0; i < count; ++i) {
        if (src[i]) memcpy(p + at, src[i], sizes[i]);
        else memset(p + at, 0, sizes[i]);
        at += sizes[i];
    }
    munmap(p, total);
    /* the server takes only a memfd that can't shrink or change under it */
    if (fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) != 0) return close(fd), -1;
    return fd;
}

int fts_mesh(fts_conn *c, uint32_t id, uint32_t vertices, const float *pos, const float *nrm, const float *uv, uint32_t indices,
            const uint32_t *idx, uint32_t nparts, const struct ft_part *parts) {
    struct ft_part whole = {0, indices, 0};
    if (!parts) parts = &whole, nparts = 1;
    const void *src[5] = {pos, nrm, uv, idx, parts};
    const size_t sizes[5] = {(size_t)vertices * 12, (size_t)vertices * 12, (size_t)vertices * 8, (size_t)indices * 4, (size_t)nparts * sizeof *parts};
    const int fd = memfd_of("ft-mesh", src, sizes, 5);
    if (fd < 0) return -1;
    struct ft_mesh m = {id, vertices, indices, nparts};
    const int r = send_msg(c, FT_MESH, &m, sizeof m, fd);
    close(fd);
    return r;
}

int fts_texture(fts_conn *c, uint32_t id, uint32_t width, uint32_t height, uint32_t format, const uint8_t *rgba) {
    const void *src[1] = {rgba};
    const size_t sizes[1] = {(size_t)width * height * 4};
    const int fd = memfd_of("ft-texture", src, sizes, 1);
    if (fd < 0) return -1;
    struct ft_texture t = {id, width, height, format};
    const int r = send_msg(c, FT_TEXTURE, &t, sizeof t, fd);
    close(fd);
    return r;
}

void fts_material_default(struct ft_material *m, uint32_t id) {
    memset(m, 0, sizeof *m);
    m->id = id;
    m->base[0] = m->base[1] = m->base[2] = m->base[3] = 1;
    m->roughness = 0.6f, m->cutoff = 0.5f, m->normal_scale = 1;
}

int fts_material(fts_conn *c, const struct ft_material *m) {
    struct ft_material wire = *m;
    if (!(c->capabilities & FT_CAP_TEXT)) wire.flags &= ~FT_MAT_TEXT;
    return send_msg(c, FT_MATERIAL, &wire, sizeof wire, -1);
}

int fts_free(fts_conn *c, uint32_t kind, uint32_t id) {
    struct ft_free f = {kind, id};
    return send_msg(c, FT_FREE, &f, sizeof f, -1);
}

int fts_entity(fts_conn *c, uint32_t id, uint32_t scene, uint32_t parent, const char *name) {
    struct ft_entity e;
    memset(&e, 0, sizeof e);
    e.id = id, e.scene = scene, e.parent = parent;
    snprintf(e.name, sizeof e.name, "%s", name ? name : "");
    return send_msg(c, FT_ENTITY, &e, sizeof e, -1);
}

int fts_entity_gone(fts_conn *c, uint32_t id) {
    struct ft_id e = {id};
    return send_msg(c, FT_ENTITY_GONE, &e, sizeof e, -1);
}

int fts_transform(fts_conn *c, uint32_t id, const float m[12]) {
    struct ft_transform t;
    t.id = id;
    memcpy(t.m, m, sizeof t.m);
    return send_msg(c, FT_TRANSFORM, &t, sizeof t, -1);
}

int fts_model(fts_conn *c, uint32_t id, uint32_t mesh, uint32_t count, const uint32_t *materials) {
    struct ft_model m;
    memset(&m, 0, sizeof m);
    if (count > FT_MAX_MODEL_MATERIALS) return errno = EINVAL, -1;
    m.id = id, m.mesh = mesh, m.count = count;
    if (count) memcpy(m.materials, materials, count * sizeof *materials);
    return send_msg(c, FT_MODEL, &m, sizeof m, -1);
}

int fts_input(fts_conn *c, uint32_t id, uint32_t flags, const float centre[3], const float half[3]) {
    struct ft_input in;
    memset(&in, 0, sizeof in);
    in.id = id, in.flags = flags;
    if (centre) memcpy(in.centre, centre, sizeof in.centre);
    if (half) memcpy(in.half, half, sizeof in.half);
    return send_msg(c, FT_INPUT, &in, sizeof in, -1);
}

int fts_enabled(fts_conn *c, uint32_t id, int on) {
    struct ft_enabled e = {id, on ? 1u : 0u};
    return send_msg(c, FT_ENABLED, &e, sizeof e, -1);
}

int fts_opacity(fts_conn *c, uint32_t id, float opacity) {
    struct ft_opacity o = {id, opacity};
    return send_msg(c, FT_OPACITY, &o, sizeof o, -1);
}

int fts_drag_poses(fts_conn *c) {
    return c->capabilities & FT_CAP_DRAG_POSES ? send_msg(c, FT_DRAG_POSES, NULL, 0, -1) : 0;
}

int fts_hands_stop(fts_conn *c, int on) {
    struct ft_hands_stop h = {on ? 1u : 0u};
    return c->capabilities & FT_CAP_HANDS_STOP ? send_msg(c, FT_HANDS_STOP, &h, sizeof h, -1) : 0;
}

int fts_watch_activity(fts_conn *c) {
    return c->capabilities & FT_CAP_ACTIVITY ? send_msg(c, FT_WATCH_ACTIVITY, NULL, 0, -1) : 0;
}

int fts_track(fts_conn *c, uint32_t flags) {
    struct ft_track t = {flags};
    return send_msg(c, FT_TRACK, &t, sizeof t, -1);
}

int fts_commit(fts_conn *c) {
    if (send_msg(c, FT_COMMIT, NULL, 0, -1)) return -1;
    ++c->commits;
    return 0;
}

uint64_t fts_commits(const fts_conn *c) { return c->commits; }
