// A model read from a file, before it goes to framespace (include/ftspace_asset.h): what the USD
// and glTF readers fill, and what the protocol needs. Materials name textures by their index
// here plus one (0: none); the send gives them the app's ids.
#pragma once

#include "ftspace_proto.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ftasset {

struct Image {
    int width = 0, height = 0;
    bool srgb = true;              // colour (sRGB) or data (normals, metallic-roughness)
    std::vector<uint8_t> rgba;     // rows top first
};

struct Mesh {
    std::vector<float> pos, nrm, uv;   // 3, 3 and 2 a vertex
    std::vector<uint32_t> idx;         // triangles, counter-clockwise from outside
    std::vector<ft_part> parts;        // each part's slot names a material in its node's list
};

struct Node {
    std::string name;
    int parent = -1;               // an earlier node, or -1: under the model's root
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // to its parent, 3x4 row-major
    int mesh = -1;
    std::vector<uint32_t> mats;    // material index for each slot
    // Reality Composer Pro's components (USD only): whether it takes taps and drags, and the box
    // round its collider, hit as `shape` (FT_IN_ROUND, FT_IN_CAPSULE, or 0: all of it)
    bool input = false, collides = false;
    uint32_t shape = 0;
    float lo[3] = {}, hi[3] = {};
};

struct Asset {
    std::vector<Image> images;
    std::vector<ft_material> mats;  // id unused; textures are image index + 1
    std::vector<Mesh> meshes;
    std::vector<Node> nodes;
    float root[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // the file's units and up axis -> metres, +y up
};

constexpr int kMaxSide = FT_MAX_TEXTURE_SIDE;
// A model's textures together, bytes: past this they're halved, so one model can't take the app's
// whole allowance (FT_MAX_BYTES). visionOS gets there by compressing them.
constexpr size_t kMaxTextures = size_t(96) << 20;

bool LoadUsd(const std::string &path, Asset &out, std::string &err);
bool LoadGltf(const std::string &path, Asset &out, std::string &err);

// ---- shared by the readers (asset.cpp, images.cpp) ----

// PNG or JPEG bytes into pixels, halved until no side is past kMaxSide. False when they're neither.
bool DecodeImage(const uint8_t *data, size_t size, Image &out);
// The largest pictures halved, data (normals, roughness) before colour, until all fit in `bytes`.
void ShrinkTo(std::vector<Image> &images, size_t bytes);
// A whole file, up to `limit` bytes.
bool ReadFile(const std::string &path, size_t limit, std::vector<uint8_t> &out);
// Whether `name`, a file a model names, stays inside the model's folder: relative, without "..".
bool InsideFolder(const std::string &name);
// Normals for a mesh that has none: each vertex the mean of its triangles' faces.
void ComputeNormals(Mesh &m);
// The material USD and glTF fall back to: grey, rough, lit.
ft_material DefaultMaterial(float r = 0.18f, float g = 0.18f, float b = 0.18f);
// a * b, both 3x4 row-major transforms
void Mul(const float a[12], const float b[12], float out[12]);

}  // namespace ftasset
