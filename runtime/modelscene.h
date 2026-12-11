// Scenes framespace makes itself (admin commands, README.md): a model file's body as one mesh with
// its materials and textures, drawn rigid in its rest pose; and the demo, a cube, a ball and a
// cone of three materials. No GPU here (the tests use it).
#pragma once

#include "../lib/model/bodyfile.h"
#include "world.h"

#include <vector>

namespace modelscene {

struct Scene {
    world::MeshData mesh;
    std::vector<ft_material> mats;           // texture ids are 1-based into `textures`
    std::vector<world::TextureData> textures;
};

// The body as a scene: metres, its own origin on its floor (as the model file has it).
Scene FromBody(const bodyfile::Body &b);
// The demo: three shapes side by side on a floor at y = 0, 0.6 m wide in all.
Scene Demo();

}  // namespace modelscene
