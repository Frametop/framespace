// A picture of a volume (picture.h): drawn the way ft-space draws it live, with its renderer
// (meshgpu.h) on its sheet (sheetplan.h, backend.h), offscreen.
#include "picture.h"

#include "../avatar/view/canvas.h"
#include "backend.h"
#include "modelscene.h"
#include "volume.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace spacepicture {

using avatar::Vec;

namespace {

using volume::kPi;
constexpr double kEyesUp = 1.6;   // the eyes that look, metres

}  // namespace

int Snapshot(const Ask &ask) {
    bodyfile::Body body;
    std::string name, err;
    if (!volume::Load(ask.model, body, name, err)) return std::fprintf(stderr, "space: %s\n", err.c_str()), 1;
    volume::Place place;
    place.yaw = ask.yaw * kPi / 180, place.scale = ask.scale;
    if (!volume::Valid(place)) return std::fprintf(stderr, "space: a scale outside %.2f to %.0f\n", volume::kSmallest, volume::kLargest), 1;
    // the eyes: in front of it (toward -z), turned `round` about it, looking level at the middle of it
    const double r = ask.round * kPi / 180, away = std::min(std::max(ask.away, 0.3), 20.0);
    const Vec from{-std::sin(r), 0, -std::cos(r)};
    const Vec mid = from * away + Vec{0, kEyesUp, 0};
    const backend::Head head = sheetplan::HeadAt(mid, from * -1);

    const int side = std::min(std::max(ask.size, 64), 1024);
    canvas::Canvas canvas;
    meshgpu::Renderer renderer;
    int status = 1;
    if (canvas.Open(2 * side * canvas::kFine, side * canvas::kFine) && renderer.Init("space")) {
        {
            world::World world(renderer);
            world::App &own = world.Join();
            const modelscene::Scene s = modelscene::FromBody(body);
            if (!world.Make(own, 1, name, s.mesh, s.mats, s.textures, err)) {
                std::fprintf(stderr, "space: %s\n", err.c_str());
            } else {
                world.Move(own.id(), 1, math34::YawAt(place.yaw, place.scale, 0, 0, 0));
                const std::vector<world::Draw> draws = world.Draws();
                sheetplan::Plan plan;
                meshgpu::Eye eyes[2];
                if (!backend::SheetView(head, draws, side * canvas::kFine, plan, eyes)) {
                    std::fprintf(stderr, "space: nothing of it is seen from there\n");
                } else {
                    float light[3];
                    backend::Light(light);
                    glBindFramebuffer(GL_FRAMEBUFFER, canvas.fbo);
                    renderer.Draw(draws, eyes, 2, light);
                    if (canvas::Save(ask.out, canvas.Read(true), 2 * side, side)) {
                        status = 0;
                        std::printf("wrote %s: %s, on a sheet %.2f m wide from %.2f m, %dx%d an eye\n", ask.out.c_str(), name.c_str(), plan.width,
                                    (mid - plan.centre).norm(), side, side);
                    } else {
                        std::fprintf(stderr, "space: can't write %s\n", ask.out.c_str());
                    }
                }
            }
        }
        renderer.Done();
    }
    canvas.Close();
    return status;
}

}  // namespace spacepicture
