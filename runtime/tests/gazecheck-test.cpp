#include "../gazecheck.h"
#include <cassert>

using namespace gazecheck;

// An asymmetric GL frustum in tangents, like the Frame's lenses.
static Eye Lens(int side) {
    Eye eye{};
    const double l = side ? -1.05 : -1.25, r = side ? 1.25 : 1.05, b = -1.2, t = 1.1, n = .03, f = 60;
    eye.projection[0][0] = float(2 / (r - l));
    eye.projection[0][2] = float((r + l) / (r - l));
    eye.projection[1][1] = float(2 / (t - b));
    eye.projection[1][2] = float((t + b) / (t - b));
    eye.projection[2][2] = float(-(f + n) / (f - n));
    eye.projection[2][3] = float(-2 * f * n / (f - n));
    eye.projection[3][2] = -1;
    // canted outward by 5 degrees, 32 mm from the middle
    const double a = (side ? -5 : 5) * kDegree, c = std::cos(a), s = std::sin(a);
    eye.toHead.m[0][0] = float(c), eye.toHead.m[0][2] = float(s), eye.toHead.m[0][3] = side ? .032f : -.032f;
    eye.toHead.m[2][0] = float(-s), eye.toHead.m[2][2] = float(c);
    return eye;
}

// What SteamVR would report for an eye looking exactly at the target.
static void Ndc(const Eye &eye, const Target &target, double (&out)[2]) {
    const Vec d = Point(target) - eye.position();
    const auto &m = eye.toHead.m;
    const Vec local{m[0][0]*d.x + m[1][0]*d.y + m[2][0]*d.z, m[0][1]*d.x + m[1][1]*d.y + m[2][1]*d.z,
                    m[0][2]*d.x + m[1][2]*d.y + m[2][2]*d.z};
    const auto &p = eye.projection;
    const double w = p[3][0]*local.x + p[3][1]*local.y + p[3][2]*local.z + p[3][3];
    out[0] = (p[0][0]*local.x + p[0][1]*local.y + p[0][2]*local.z + p[0][3]) / w;
    out[1] = (p[1][0]*local.x + p[1][1]*local.y + p[1][2]*local.z + p[1][3]) / w;
}

static std::vector<Result> Run(double flipY, double offsetX) {
    const Eye eyes[2] = {Lens(0), Lens(1)};
    std::vector<Result> results;
    for (const auto &target : Targets()) {
        Hold hold;
        for (int i = 0; i < 5; ++i) {
            double ndc[2][2];
            for (int e : {0, 1}) {
                Ndc(eyes[e], target, ndc[e]);
                ndc[e][1] *= flipY;
                ndc[e][0] += offsetX;
            }
            hold.Add(eyes, ndc, target);
        }
        results.push_back(Summarise(target, hold));
    }
    return results;
}

int main() {
    // A perfect tracker read the server's way lands on every dot in both eyes.
    const auto exact = Run(1, 0);
    for (const auto &r : exact)
        for (int e : {0, 1}) {
            assert(r.samples == 5);
            assert(std::abs(r.yaw[e][AsIs]) < 1e-3 && std::abs(r.pitch[e][AsIs]) < 1e-3);
        }
    assert(Best(exact) == AsIs);
    assert(FitOf(exact, 0, AsIs).total < 1e-3);

    // A tracker that reports y downward fits the flipped reading, and the
    // error as read grows with how far up or down the dot is.
    const auto flipped = Run(-1, 0);
    assert(Best(flipped) == FlipY);
    assert(FitOf(flipped, 1, AsIs).residual > 5);
    assert(FitOf(flipped, 1, FlipY).total < 1e-3);

    // A constant offset is a bias, not a shape error.
    const auto offset = Run(1, .05);
    const Fit fit = FitOf(offset, 0, AsIs);
    assert(fit.biasYaw > 1 && fit.residual < .5);
    assert(Best(offset) == AsIs);

    assert(Report(exact).find("best reading: as read") != std::string::npos);
    std::puts("gazecheck: ok");
    return 0;
}
