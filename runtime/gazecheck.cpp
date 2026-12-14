// fs-gazecheck: show head-fixed dots at known angles and measure how far
// SteamVR's foveation centres land from each, through the server's own
// unprojection. It waits for the headset to be worn. Look at the white
// point in each ring; the ring turns green while it measures.
// Prints per-target errors and a fit; keeps no eye samples on disk.
//
//   fs-gazecheck [--settle S] [--hold S] [--rounds N]
#include "gazecheck.h"
#include <openvr.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace {
using namespace gazecheck;
constexpr int kSide = 128;
constexpr double kRingDegrees = 3;   // the ring's outer diameter

std::vector<uint8_t> Dot(uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> px(kSide * kSide * 4, 0);
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const double d = std::hypot(x + .5 - kSide / 2.0, y + .5 - kSide / 2.0);
            uint8_t *p = &px[(y * kSide + x) * 4];
            if (d < 5) p[0] = p[1] = p[2] = p[3] = 255;                    // the point to look at
            else if (d > 52 && d < 62) p[0] = r, p[1] = g, p[2] = b, p[3] = 255;
        }
    return px;
}

// Face the head from the target's spot, so the ring stays round off-centre.
vr::HmdMatrix34_t Placement(const Target &t) {
    const Vec at = Point(t), z = (at * -1).unit(), x = Vec{0, 1, 0}.cross(z).unit(), y = z.cross(x);
    return {{{float(x.x), float(y.x), float(z.x), float(at.x)},
             {float(x.y), float(y.y), float(z.y), float(at.y)},
             {float(x.z), float(y.z), float(z.z), float(at.z)}}};
}

double Arg(int argc, char **argv, const char *name, double fallback) {
    for (int i = 1; i + 1 < argc; ++i)
        if (!std::strcmp(argv[i], name)) return std::atof(argv[i + 1]);
    return fallback;
}

void Poll(bool &quit) {
    vr::VREvent_t ev;
    while (vr::VRSystem()->PollNextEvent(&ev, sizeof ev))
        if (ev.eventType == vr::VREvent_Quit) quit = true;
}

void Pause(double seconds, bool &quit) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (!quit && std::chrono::steady_clock::now() < end) {
        Poll(quit);
        std::this_thread::sleep_for(std::chrono::milliseconds(11));
    }
}
} // namespace

int main(int argc, char **argv) {
    const double settle = Arg(argc, argv, "--settle", 1.2), hold = Arg(argc, argv, "--hold", 2.0);
    const int rounds = std::max(1, int(Arg(argc, argv, "--rounds", 1)));
    vr::EVRInitError error = vr::VRInitError_None;
    vr::VR_Init(&error, vr::VRApplication_Overlay);
    if (error != vr::VRInitError_None) {
        std::fprintf(stderr, "fs-gazecheck: SteamVR: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(error));
        return 1;
    }
    auto *system = vr::VRSystem();
    auto *overlay = vr::VROverlay();
    vr::VROverlayHandle_t dot = vr::k_ulOverlayHandleInvalid;
    if (overlay->CreateOverlay("framespace.gazecheck", "FrameSpace gaze check", &dot) != vr::VROverlayError_None) {
        std::fprintf(stderr, "fs-gazecheck: no overlay (is another check running?)\n");
        vr::VR_Shutdown();
        return 1;
    }
    const auto waiting = Dot(255, 200, 40), measuring = Dot(60, 230, 90);
    overlay->SetOverlaySortOrder(dot, 250);

    Eye eyes[2];
    for (int e : {0, 1}) {
        const auto p = system->GetProjectionMatrix(vr::EVREye(e), sheetplan::kNear, sheetplan::kFar);
        const auto t = system->GetEyeToHeadTransform(vr::EVREye(e));
        std::memcpy(eyes[e].projection, p.m, sizeof p.m);
        std::memcpy(eyes[e].toHead.m, t.m, sizeof t.m);
    }

    bool quit = false;
    std::vector<Result> results;
    std::printf("fs-gazecheck: waiting for the headset to be worn\n");
    std::fflush(stdout);
    while (!quit && system->GetTrackedDeviceActivityLevel(vr::k_unTrackedDeviceIndex_Hmd) != vr::k_EDeviceActivityLevel_UserInteraction)
        Pause(.5, quit);
    std::printf("fs-gazecheck: look at the white point inside each ring; it turns green while measuring\n");
    std::fflush(stdout);
    bool first = true;
    for (int round = 0; round < rounds && !quit; ++round)
        for (const auto &target : Targets()) {
            if (quit) break;
            const auto at = Placement(target);
            overlay->SetOverlayWidthInMeters(dot, float(2 * target.metres * std::tan(kRingDegrees / 2 * kDegree)));
            overlay->SetOverlayTransformTrackedDeviceRelative(dot, vr::k_unTrackedDeviceIndex_Hmd, &at);
            overlay->SetOverlayRaw(dot, (void *)waiting.data(), kSide, kSide, 4);
            overlay->ShowOverlay(dot);
            std::printf("  %s\n", target.name);
            std::fflush(stdout);
            Pause(first ? settle + 3 : settle, quit);   // time to find the first ring
            first = false;
            overlay->SetOverlayRaw(dot, (void *)measuring.data(), kSide, kSide, 4);
            Hold samples;
            const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(hold);
            while (!quit && std::chrono::steady_clock::now() < end) {
                vr::HmdVector2_t c[2]{};
                if (system->GetEyeTrackedFoveationCenter(c, c + 1) && (c[0].v[0] || c[0].v[1] || c[1].v[0] || c[1].v[1])) {
                    const double ndc[2][2] = {{c[0].v[0], c[0].v[1]}, {c[1].v[0], c[1].v[1]}};
                    samples.Add(eyes, ndc, target);
                } else {
                    ++samples.missing;
                }
                Poll(quit);
                std::this_thread::sleep_for(std::chrono::milliseconds(11));
            }
            results.push_back(Summarise(target, samples));
        }
    overlay->DestroyOverlay(dot);
    vr::VR_Shutdown();
    std::printf("%s", Report(results).c_str());
    return 0;
}
