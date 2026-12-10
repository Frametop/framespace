// How ft-space shows its one shared pass in SteamVR (DESIGN.md, "How ft-space draws"):
//
//  - Sheet (the default): one overlay facing the head through the nearest scene, as big as what
//    both eyes see of every scene, each eye's half drawn as a view through it from that eye.
//  - Projection: two projection overlays, one per eye, each showing its half of the picture at
//    that eye's own pose and lens.
//
// Both draw every scene into one picture with one depth buffer, through three buffers SteamVR
// reads with no copy, and put a picture up only once the GPU has finished it.
#pragma once

#include "../avatar/view/mirror.h"
#include "meshgpu.h"
#include "sheetplan.h"
#include "vroutput.h"

#include <memory>
#include <string>

namespace backend {

using sheetplan::Head;

class Backend {
public:
    virtual ~Backend() = default;
    // Its overlays, at `order` among SteamVR's, and buffers, each eye's picture `side` pixels
    // square. False with a line on stderr.
    virtual bool Make(const vroutput::Maker &maker, int side, int order) = 0;
    virtual void Free(const vroutput::Maker &maker) = 0;
    // Draws `draws` for `head` into the next buffer. False when nothing was drawn (then it hides).
    virtual bool Draw(const Head &head, const std::vector<world::Draw> &draws, const meshgpu::Renderer &r, const vroutput::Maker &maker) = 0;
    // A finished picture goes up. True when one did.
    virtual bool Show(const vroutput::Maker &maker) = 0;
    virtual void Hide() = 0;
    virtual bool drawing() const = 0;
    virtual bool visible() const = 0;
    // The overlay SteamVR's laser lands on and where it stands now, when this backend has one
    // (the sheet). The projection layer takes no laser.
    virtual bool Pointable(vr::VROverlayHandle_t &overlay, mirror::Glass &at) const {
        (void)overlay, (void)at;
        return false;
    }
};

// The sheet for `head` and each eye's view through it, each eye `side` pixels square, side by
// side. False when there is nothing in front of either eye to draw.
bool SheetView(const Head &head, const std::vector<world::Draw> &draws, int side, sheetplan::Plan &plan, meshgpu::Eye eyes[2]);

// The light every scene is lit by: a direction toward it, in the room.
void Light(float out[3]);

// "sheet" or "projection"; null for a name it doesn't know.
std::unique_ptr<Backend> Make(const std::string &name);

}  // namespace backend
