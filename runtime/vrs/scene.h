#pragma once
#include "map.h"
#include "lab.h"
namespace vrs {
struct Vertex {
    float p[3], normal[3], uv[2];
};
struct Item {
    viewmath::Mat4 matrix;
    float color[4];
};
struct Part {
    int eye;
    uint32_t first, count;
    Item item;
};
struct Scene {
    int width, height;
    Map map;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Part> parts;
    Scene(const std::vector<world::Draw> &draws, const meshgpu::Eye *eyes);
};
} // namespace vrs
