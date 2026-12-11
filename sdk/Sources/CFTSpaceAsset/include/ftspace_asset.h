/* libftspace's models from files: USD (.usd, .usda, .usdc, .usdz) and glTF (.gltf, .glb), the way
 * RealityKit's Entity(named:) and ModelEntity(contentsOf:) load them. A model loads in the app's
 * process, into meshes, materials, textures and a tree of entities, and goes to framespace through
 * the protocol like anything else the app makes (ftspace.h): framespace never reads a file of an
 * app's.
 *
 * What a model keeps: its node tree and transforms (less the nodes with nothing to draw at or
 * below them), triangle meshes (polygons are cut into
 * triangles) with normals and one UV set, a material per GeomSubset or glTF primitive, and
 * UsdPreviewSurface or glTF metallic-roughness materials (base colour, metallic, roughness,
 * emissive, normal map, opacity, cut-out, double-sided, unlit) with PNG and JPEG textures. What
 * it drops: animation, skinning, blend shapes, vertex colours (a constant displayColor is kept),
 * cameras, lights, points and curves, MaterialX graphs past a preview surface, and texture
 * transforms. */
#ifndef FTSPACE_ASSET_H
#define FTSPACE_ASSET_H

#include "ftspace.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fts_asset fts_asset;

/* The model in the file at `path`, read by its extension. NULL with a reason in `err` when it
 * can't be read, or has nothing to draw. */
fts_asset *fts_asset_load(const char *path, char *err, size_t err_size);
void fts_asset_free(fts_asset *a);

struct fts_asset_info {
    uint32_t entities, meshes, materials, textures, triangles;
    float lo[3], hi[3];   /* its box in metres, +y up, as fts_asset_send places it */
};
void fts_asset_info(const fts_asset *a, struct fts_asset_info *out);

/* The next free id of each kind an app has; fts_asset_send takes its ids from here and moves
 * each past what it took. */
struct fts_ids {
    uint32_t entity, mesh, texture, material;
};

/* Sends the model into `scene`, under `parent` (0: a root of the scene), and returns its root
 * entity: the model in metres with +y up, at the identity until the app moves it. 0 with errno
 * set when a send failed (ftspace.h). Nothing shows until fts_commit. */
uint32_t fts_asset_send(fts_conn *c, const fts_asset *a, uint32_t scene, uint32_t parent, struct fts_ids *ids);

/* ---- reading a model in the app, for a library that keeps its own tree (the Swift SDK's
 * Entity(named:)). Pointers stay valid until fts_asset_free. ---- */

/* The transform from the file's units and up axis to metres, +y up: the root's. */
void fts_asset_root(const fts_asset *a, float m[12]);

struct fts_asset_image {
    uint32_t width, height;
    uint32_t format;              /* FT_RGBA8_SRGB or FT_RGBA8_LINEAR */
    const uint8_t *rgba;          /* rows top first */
};
/* Image `i` (0 to textures - 1). 0, or -1 with EINVAL past the end; the same for those below. */
int fts_asset_image(const fts_asset *a, uint32_t i, struct fts_asset_image *out);

struct fts_asset_mesh {
    uint32_t vertices, indices, parts;
    const float *pos, *nrm, *uv;  /* 3, 3 and 2 a vertex; nrm and uv may be NULL */
    const uint32_t *idx;
    const struct ft_part *part;
};
int fts_asset_mesh(const fts_asset *a, uint32_t i, struct fts_asset_mesh *out);

/* Material `i`. Its texture fields hold an image's index plus one (0: none), not an id. */
int fts_asset_material(const fts_asset *a, uint32_t i, struct ft_material *out);

struct fts_asset_node {
    const char *name;
    int32_t parent;               /* an earlier node, or -1: under the root */
    float m[12];                  /* to its parent */
    int32_t mesh;                 /* -1: none */
    uint32_t materials;           /* one material index a slot */
    const uint32_t *mats;
    int32_t input;                /* Reality Composer Pro gave it an input target (USD only) */
    int32_t collides;             /* and a collider: the box round it, in the node's space */
    float lo[3], hi[3];
    uint32_t shape;               /* what of that box is hit: FT_IN_ROUND, FT_IN_CAPSULE, or 0: all of it */
};
/* Node `i`, 0 to entities - 2 (the root isn't a node), parents before children. */
int fts_asset_node(const fts_asset *a, uint32_t i, struct fts_asset_node *out);

/* A picture on its own (RealityKit's TextureResource(named:)): the PNG or JPEG at `path` as
 * RGBA8, rows top first, halved to the protocol's largest side. `out->rgba` is the caller's to
 * free(). 0, or -1 with a reason in `err`. */
int fts_image_load(const char *path, struct fts_asset_image *out, char *err, size_t err_size);

#ifdef __cplusplus
}
#endif

#endif
