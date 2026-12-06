// A picture of a volume (picture.h).
#include "picture.h"

#include "../avatar/view/bodygpu.h"
#include "../avatar/view/canvas.h"
#include "../avatar/view/windowview.h"
#include "volume.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace spacepicture {

using avatar::Vec;

namespace {

using volume::kPi;
constexpr double kEyesApart = 0.064, kEyesUp = 1.6;   // the eyes that look, metres

}  // namespace

int Snapshot(const Ask &ask) {
    bodyfile::Body body;
    std::string name, err;
    if (!volume::Load(ask.model, body, name, err)) return std::fprintf(stderr, "space: %s\n", err.c_str()), 1;
    volume::Place place;
    place.yaw = ask.yaw * kPi / 180, place.scale = ask.scale;
    if (!volume::Valid(place)) return std::fprintf(stderr, "space: a scale outside %.2f to %.0f\n", volume::kSmallest, volume::kLargest), 1;
    // the eyes: in front of it (toward -z), turned `round` about it, looking at it level
    const double r = ask.round * kPi / 180, away = std::min(std::max(ask.away, 0.3), 20.0);
    const Vec from{-std::sin(r), 0, -std::cos(r)};
    const Vec mid = from * away + Vec{0, kEyesUp, 0};
    const Vec right = (from * -1).cross(Vec{0, 1, 0}).unit() * (kEyesApart / 2);
    const Vec eyes[2] = {mid - right, mid + right};
    volume::View view;
    if (!volume::Seen(billboard::Balls(body), place, eyes, view)) return std::fprintf(stderr, "space: nothing of it is seen from there\n"), 1;

    const int side = std::min(std::max(ask.size, 64), 1024);
    canvas::Canvas canvas;
    bodygpu::Painter painter;
    bodygpu::Avatar avatar;
    int status = 1;
    if (canvas.Open(2 * side * canvas::kFine, side * canvas::kFine) && painter.Init("space")) {
        avatar.Upload(painter, body);
        float bones[bodyfile::kRoles][12];
        volume::Bones(place, bones);
        windowview::Draw(painter, avatar, bones, view.clip, view.sees, billboard::Light(), side * canvas::kFine, side * canvas::kFine);
        if (canvas::Save(ask.out, canvas.Read(true), 2 * side, side)) {
            status = 0;
            std::printf("wrote %s: %s, on a sheet %.2f m wide from %.2f m, %dx%d an eye\n", ask.out.c_str(), name.c_str(), view.sheet.glass.width,
                        (mid - view.sheet.glass.centre).norm(), side, side);
        } else {
            std::fprintf(stderr, "space: can't write %s\n", ask.out.c_str());
        }
    }
    avatar.Free(), painter.Done(), canvas.Close();
    return status;
}

}  // namespace spacepicture
