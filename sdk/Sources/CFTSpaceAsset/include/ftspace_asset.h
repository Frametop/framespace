/* libftspace's models from files: USD (.usd, .usda, .usdc, .usdz) and glTF (.gltf, .glb), the way
 * RealityKit's Entity(named:) and ModelEntity(contentsOf:) load them. A model loads in the app's
 * process, into meshes, materials, textures and a tree of entities, and goes to ft-space through
 * the protocol like anything else the app makes (ftspace.h): ft-space never reads a file of an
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

#ifdef __cplusplus
}
#endif

#endif
