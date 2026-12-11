// How long the GPU and CPU take over a picture of what's in the shared space now (ft-space
// --headless OUT --bench N): drawn as the live sheet draws it, the same size and with its edges
// smoothed the same way, N times over.
#pragma once

#include "backend.h"
#include "meshgpu.h"

namespace bench {

// With the GPU's context current. `side`: an eye's picture, pixels at most each way. One line on
// stdout; false with one on stderr when it can't.
bool Run(const meshgpu::Renderer &renderer, const backend::Head &head, const std::vector<world::Draw> &draws, const std::vector<float> &holes, int side,
         int pictures);

}  // namespace bench
