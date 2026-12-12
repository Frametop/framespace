// How long the GPU and CPU take over a picture of what's in the shared space now (framespace
// --headless OUT --bench N): drawn as the live sheet draws it, the same size and with its edges
// smoothed the same way, N times over.
#pragma once

#include "backend.h"
#include "meshgpu.h"

namespace bench {

// Controlled synthetic cards, with no app or SteamVR connection.
int Chart();
bool FocusChart(meshgpu::Renderer &renderer);

// With the GPU's context current. Report the initial sheet and timing of the full replay.
bool Run(const meshgpu::Renderer &renderer, const backend::Head &head, const std::vector<world::Draw> &draws, quality::Request request, int pictures, bool motion);

}  // namespace bench
