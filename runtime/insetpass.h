#pragma once
#include "insetplan.h"
#include "meshgpu.h"
#include "rendertarget.h"

namespace inset {
class Pass {
public:
    bool Make();
    ~Pass();
    bool Draw(GLuint destination, const meshgpu::Renderer &renderer, const std::vector<world::Draw> &draws,
              const meshgpu::Eye eyes[2], const float light[3], const Mask &mask, bool debug = false);
    int samples = 0;
private:
    rendertarget::Gl gl_;
    rendertarget::Target scratch_;
    GLuint program_ = 0;
    GLint eye_ = -1, direction_ = -1, fade_ = -1, debug_ = -1;
};
} // namespace inset
