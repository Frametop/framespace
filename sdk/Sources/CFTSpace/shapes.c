/* libftspace's shapes (ftspace.h): meshes made from sizes, as RealityKit's MeshResource makes them. */
#include "include/ftspace.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265358979f

void fts_shape_free(struct fts_shape *s) {
    free(s->pos), free(s->nrm), free(s->uv), free(s->idx);
    memset(s, 0, sizeof *s);
}

static int alloc(struct fts_shape *s, uint32_t v, uint32_t i) {
    memset(s, 0, sizeof *s);
    s->pos = calloc((size_t)v * 3, sizeof(float));
    s->nrm = calloc((size_t)v * 3, sizeof(float));
    s->uv = calloc((size_t)v * 2, sizeof(float));
    s->idx = calloc(i, sizeof(uint32_t));
    if (!s->pos || !s->nrm || !s->uv || !s->idx) return fts_shape_free(s), -1;
    return 0;
}

static void vert(struct fts_shape *s, float x, float y, float z, float nx, float ny, float nz, float u, float v) {
    const uint32_t k = s->vertices++;
    s->pos[k * 3] = x, s->pos[k * 3 + 1] = y, s->pos[k * 3 + 2] = z;
    s->nrm[k * 3] = nx, s->nrm[k * 3 + 1] = ny, s->nrm[k * 3 + 2] = nz;
    s->uv[k * 2] = u, s->uv[k * 2 + 1] = v;
}

static void tri(struct fts_shape *s, uint32_t a, uint32_t b, uint32_t c) {
    s->idx[s->indices++] = a, s->idx[s->indices++] = b, s->idx[s->indices++] = c;
}

/* a quad from its corners counter-clockwise seen from where `n` points */
static void quad(struct fts_shape *s, const float c[4][3], const float n[3]) {
    const uint32_t b = s->vertices;
    const float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    for (int i = 0; i < 4; ++i) vert(s, c[i][0], c[i][1], c[i][2], n[0], n[1], n[2], uv[i][0], uv[i][1]);
    tri(s, b, b + 1, b + 2), tri(s, b, b + 2, b + 3);
}

int fts_shape_box(struct fts_shape *s, float w, float h, float d) {
    if (alloc(s, 24, 36)) return -1;
    const float x = w / 2, y = h / 2, z = d / 2;
    const float faces[6][4][3] = {
        {{-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z}},       /* +z */
        {{x, -y, -z}, {-x, -y, -z}, {-x, y, -z}, {x, y, -z}},   /* -z */
        {{x, -y, z}, {x, -y, -z}, {x, y, -z}, {x, y, z}},       /* +x */
        {{-x, -y, -z}, {-x, -y, z}, {-x, y, z}, {-x, y, -z}},   /* -x */
        {{-x, y, z}, {x, y, z}, {x, y, -z}, {-x, y, -z}},       /* +y */
        {{-x, -y, -z}, {x, -y, -z}, {x, -y, z}, {-x, -y, z}},   /* -y */
    };
    const float normals[6][3] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
    for (int f = 0; f < 6; ++f) quad(s, faces[f], normals[f]);
    return 0;
}

int fts_shape_plane(struct fts_shape *s, float w, float d) {
    if (alloc(s, 4, 6)) return -1;
    const float x = w / 2, z = d / 2;
    const float c[4][3] = {{-x, 0, z}, {x, 0, z}, {x, 0, -z}, {-x, 0, -z}}, n[3] = {0, 1, 0};
    quad(s, c, n);
    return 0;
}

int fts_shape_plane_upright(struct fts_shape *s, float w, float h) {
    if (alloc(s, 4, 6)) return -1;
    const float x = w / 2, y = h / 2;
    const float c[4][3] = {{-x, -y, 0}, {x, -y, 0}, {x, y, 0}, {-x, y, 0}}, n[3] = {0, 0, 1};
    quad(s, c, n);
    return 0;
}

int fts_shape_sphere(struct fts_shape *s, float radius, int segments) {
    if (segments < 6) segments = 6;
    if (segments > 256) segments = 256;
    const int rings = segments / 2;
    if (alloc(s, (uint32_t)((rings + 1) * (segments + 1)), (uint32_t)(rings * segments * 6))) return -1;
    for (int r = 0; r <= rings; ++r) {
        const float th = PI_F * (float)r / (float)rings, y = cosf(th), rr = sinf(th);
        for (int k = 0; k <= segments; ++k) {
            const float ph = 2 * PI_F * (float)k / (float)segments, x = rr * sinf(ph), z = rr * cosf(ph);
            vert(s, x * radius, y * radius, z * radius, x, y, z, (float)k / (float)segments, (float)r / (float)rings);
        }
    }
    for (int r = 0; r < rings; ++r)
        for (int k = 0; k < segments; ++k) {
            const uint32_t a = (uint32_t)(r * (segments + 1) + k), b = a + (uint32_t)segments + 1;
            if (r) tri(s, a, b, a + 1);
            if (r < rings - 1) tri(s, a + 1, b, b + 1);
        }
    return 0;
}

/* round the y axis from y0 (radius r0) to y1 (radius r1), with caps where a radius isn't 0 */
static int lathe(struct fts_shape *s, float y0, float r0, float y1, float r1, int segments) {
    if (segments < 3) segments = 3;
    if (segments > 256) segments = 256;
    const uint32_t n = (uint32_t)segments;
    if (alloc(s, (n + 1) * 2 + (n + 1) * 2 + 2, n * 6 + n * 6)) return -1;
    const float slope = (r0 - r1) / (y1 - y0), len = sqrtf(1 + slope * slope);
    for (uint32_t k = 0; k <= n; ++k) {
        const float ph = 2 * PI_F * (float)k / (float)n, sx = sinf(ph), cz = cosf(ph), u = (float)k / (float)n;
        vert(s, sx * r0, y0, cz * r0, sx / len, slope / len, cz / len, u, 1);
        vert(s, sx * r1, y1, cz * r1, sx / len, slope / len, cz / len, u, 0);
    }
    for (uint32_t k = 0; k < n; ++k) {   /* a cone's point leaves one of each pair empty */
        const uint32_t a = k * 2;
        tri(s, a, a + 2, a + 3), tri(s, a, a + 3, a + 1);
    }
    const float ys[2] = {y0, y1}, rs[2] = {r0, r1};
    for (int cap = 0; cap < 2; ++cap) {
        if (rs[cap] <= 0) continue;
        const float ny = cap ? 1.f : -1.f;
        const uint32_t centre = s->vertices;
        vert(s, 0, ys[cap], 0, 0, ny, 0, 0.5f, 0.5f);
        for (uint32_t k = 0; k <= n; ++k) {
            const float ph = 2 * PI_F * (float)k / (float)n, sx = sinf(ph), cz = cosf(ph);
            vert(s, sx * rs[cap], ys[cap], cz * rs[cap], 0, ny, 0, 0.5f + sx / 2, 0.5f - cz / 2);
        }
        for (uint32_t k = 0; k < n; ++k) {
            if (cap) tri(s, centre, centre + 1 + k, centre + 2 + k);
            else tri(s, centre, centre + 2 + k, centre + 1 + k);
        }
    }
    return 0;
}

int fts_shape_cylinder(struct fts_shape *s, float height, float radius, int segments) {
    return lathe(s, -height / 2, radius, height / 2, radius, segments);
}

int fts_shape_cone(struct fts_shape *s, float height, float radius, int segments) {
    return lathe(s, -height / 2, radius, height / 2, 0, segments);
}

int fts_send_shape(fts_conn *c, uint32_t mesh, const struct fts_shape *s) {
    return fts_mesh(c, mesh, s->vertices, s->pos, s->nrm, s->uv, s->indices, s->idx, 0, NULL);
}
