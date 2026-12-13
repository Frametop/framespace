// A single stereo atlas containing both peripheral views and both detail
// tiles. The destination belongs to the caller and has a single sample.
#pragma once

#include "cropplan.h"
#include "meshgpu.h"
#include "rendertarget.h"

namespace focus {

class Pass {
public:
    bool Make();
    ~Pass();
    bool Draw(GLuint destination, const meshgpu::Renderer &renderer, const std::vector<world::Draw> &draws,
              const meshgpu::Eye eyes[2], const float light[3], const Centres *target);
    unsigned pairs = 0, baseOnly = 0, textPairs = 0;
    static constexpr int width = 2 * kBase, height = kBase + kTileHeight;
    static constexpr uint64_t bytes = uint64_t(width) * height * (4 + 2 * 4);
private:
    rendertarget::Gl gl_;
    rendertarget::Target scratch_;
    GLuint program_ = 0;
    GLint regions_, extent_, base_, tile_, feather_, slot_, label_, labelSlot_;
};

}  // namespace focus
