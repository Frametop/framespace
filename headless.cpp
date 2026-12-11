// ft-space with no headset (headless.h).
#include "headless.h"

#include "../avatar/view/canvas.h"
#include "admin.h"
#include "apps.h"
#include "backend.h"
#include "bench.h"
#include "handsin.h"
#include "tracking.h"

#include <signal.h>
#include <time.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace headless {

namespace {

constexpr int kBenchSide = 2048;   // the live picture's, as samples/run.sh opens it
constexpr auto kDrawEvery = std::chrono::milliseconds(50);

volatile sig_atomic_t g_stop = 0;
void Stop(int) { g_stop = 1; }

int64_t MonoNs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
}

}  // namespace

int Run(const space::Ask &ask, const std::string &out) {
    signal(SIGINT, Stop);
    signal(SIGTERM, Stop);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const int side = std::min(std::max(ask.side, 64), 1024);
    canvas::Canvas canvas;
    meshgpu::Renderer renderer;
    if (!canvas.Open(2 * side * canvas::kFine, side * canvas::kFine) || !renderer.Init("space")) return canvas.Close(), 1;
    int status = 0;
    {
        world::World world(renderer);
        admin::Looking looking;
        world.PlaceWith(admin::PlaceAhead, &looking);
        input::Input in(world);
        admin::Admin own(world, in);
        apps::Listener listener(world);
        if (!own.Open(ask.own) || !listener.Open(ask.apps)) status = 1;
        const backend::Head head = sheetplan::HeadAt(looking.between, looking.ahead);
        if (status == 0) {
            std::printf("ft-space: headless, %dx%d an eye, to %s; commands on @%s, apps on @%s\n", side, side, out.c_str(), ask.own.c_str(), ask.apps.c_str());
            if (ask.demo) own.Demo(looking);
        }
        // hands from files as ft-hands', seen by the still head
        handsin::HandsIn hands(ask.hands);
        tracking::Tracking tracking;
        handcut::Mat pose;
        std::memcpy(pose.m, head.pose.m, sizeof pose.m);
        const float eye[3] = {float(looking.between.x), float(looking.between.y), float(looking.between.z)};
        in.SetEye(eye);
        const auto start = std::chrono::steady_clock::now();
        auto drawnAt = start - kDrawEvery, tickedAt = start;
        uint64_t drawn = ~0ull, drawnInput = ~0ull, drawnVeil = 0;
        int pictures = 0;
        while (status == 0 && !g_stop && !own.quit() &&
               (ask.seconds <= 0 || std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < ask.seconds)) {
            const auto now = std::chrono::steady_clock::now();
            char line[120];
            std::snprintf(line, sizeof line, "%zu apps, %zu scenes; %d pictures", listener.count(), world.Scenes().size(), pictures);
            own.Tick(looking, line);
            listener.Tick();
            hands.Tick(ask.hands.empty() ? nullptr : &pose, MonoNs(), world.Scenes());
            tracking.Tick(world, &pose, hands.hands(), hands.sightings(), MonoNs());
            std::vector<input::Touch> touches = own.Touches();
            touches.insert(touches.end(), hands.touches().begin(), hands.touches().end());
            in.Tick(own.Pointers(), touches, std::chrono::duration<double>(now - tickedAt).count(), hands.pinches());
            tickedAt = now;
            listener.Flush();
            if ((world.version() != drawn || in.version() != drawnInput || hands.veil().version() != drawnVeil) && now - drawnAt >= kDrawEvery) {
                std::vector<world::Draw> draws = world.Draws();
                in.AddDraws(draws);
                sheetplan::Plan plan;
                meshgpu::Eye eyes[2];
                glBindFramebuffer(GL_FRAMEBUFFER, canvas.fbo);
                if (backend::SheetView(head, draws, side * canvas::kFine, plan, eyes)) {
                    float light[3];
                    backend::Light(light);
                    renderer.Draw(draws, eyes, 2, light, hands.veil().triangles());
                } else {
                    glClearColor(0, 0, 0, 0);
                    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                }
                const std::string tmp = out + ".new.png";
                if (!canvas::Save(tmp, canvas.Read(true), 2 * side, side) || std::rename(tmp.c_str(), out.c_str()) != 0) {
                    std::fprintf(stderr, "space: can't write %s\n", out.c_str());
                    status = 1;
                }
                drawn = world.version(), drawnInput = in.version(), drawnVeil = hands.veil().version(), drawnAt = now, ++pictures;
                std::printf("drew %llu\n", static_cast<unsigned long long>(drawn));
            }
            std::this_thread::sleep_until(now + std::chrono::milliseconds(5));
        }
        if (status == 0 && ask.bench > 0) {
            std::vector<world::Draw> draws = world.Draws();
            in.AddDraws(draws);
            if (!bench::Run(renderer, head, draws, hands.veil().triangles(), kBenchSide, ask.bench)) status = 1;
        }
        in.Free();
        world.Clear();
    }
    renderer.Done();
    canvas.Close();
    return status;
}

}  // namespace headless
