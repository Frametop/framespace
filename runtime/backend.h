// How framespace shows its one shared pass in SteamVR (DESIGN.md, "How framespace draws"):
//
//  - Sheet (the default): one overlay, stood through the middle of things facing the head, as big
//    as what the eyes see of every scene and some to spare, each eye's half drawn as a view
//    through it from that eye. It's left standing while it'll do (standing.h), and changes places
//    without a jump (twosheets.h).
//  - Projection: two projection overlays, one per eye, each showing its half of the picture at
//    that eye's own pose and lens.
//
// Both draw every scene into one picture with one depth buffer, through buffers SteamVR reads
// with no copy, and put a picture up only once the GPU has finished it.
#pragma once

#include "../lib/draw/mirror.h"
#include "meshgpu.h"
#include "gputime.h"
#include "sheetplan.h"
#include "../lib/draw/vroutput.h"

#include <memory>
#include <string>

namespace latch { class Observer; }
namespace gaze { class Control; }

namespace backend {

using sheetplan::Head;
constexpr int kSamples = 2;   // edge smoothing, shared with the benchmark

// What a picture is drawn from.
struct Picture {
    const Head &head;
    const std::vector<world::Draw> &draws;
    double seconds;   // now, by some clock
    gputime::Timer &gpu;
    size_t scenes;
};

class Backend {
public:
    virtual ~Backend() = default;
    // Its overlays, at `order` among SteamVR's, and buffers, each eye's picture `side` pixels
    // square at most. False with a line on stderr.
    virtual bool Make(const vroutput::Maker &maker, int side, int order) = 0;
    virtual void Free(const vroutput::Maker &maker) = 0;
    // A desktop screen has moved since the last picture, even if the viewer hasn't.
    virtual bool ScreensChanged(double) { return false; }
    // Draws a picture into the next buffer. False when nothing was drawn (then it hides).
    virtual bool Draw(const Picture &picture, const meshgpu::Renderer &r, const vroutput::Maker &maker) = 0;
    // A finished picture goes up. Passed when one did. Call it often.
    virtual vroutput::Result Show(const vroutput::Maker &maker) = 0;
    virtual void Hide() = 0;
    virtual sheetplan::Pixels size() const = 0;   // each eye's picture now
    virtual bool drawing() const = 0;             // Draw waits for Show
    virtual std::string DetailStatus() const { return {}; }
    virtual const sheetplan::Plan *detail() const { return nullptr; }   // the detail window, while one's up
    virtual int stood() const { return 0; }       // times it has been stood somewhere
    virtual int face() const { return 0; }        // which of its overlays is seen...
    virtual bool changing() const { return false; }   // ...and whether another's taking over
    virtual double Longest() { return 0; }       // milliseconds a picture was seen for at most as it was, since the last call
    virtual bool visible() const = 0;
    virtual const sheetplan::Plan *plan() const { return nullptr; }   // the sheet, where it's one
};

// Each eye's view through a sheet, `px` big, side by side. False when neither sees through it.
bool Through(const Head &head, const sheetplan::Plan &plan, sheetplan::Pixels px, meshgpu::Eye eyes[2]);

// A square sheet for `head` and each eye's view through it, `side` pixels square. False when
// there is nothing in either eye's sight to draw.
bool SheetView(const Head &head, const std::vector<world::Draw> &draws, int side, sheetplan::Plan &plan, meshgpu::Eye eyes[2]);

// The light every scene is lit by: a direction toward it, in the room.
void Light(float out[3]);

// "sheet" or "projection"; null for a name it doesn't know.
std::unique_ptr<Backend> Make(const std::string &name, quality::Session &trial, gaze::Control *eyes, latch::Observer *observer);

}  // namespace backend
