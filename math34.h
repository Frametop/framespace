// 3x4 row-major transforms, as the protocol (ftspace_proto.h) and SteamVR carry them: rows x, y,
// z of [rotation*scale | translation]. Header only.
#pragma once

#include <cmath>
#include <cstring>

namespace math34 {

struct M {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};

// b first, then a.
inline M Mul(const M &a, const M &b) {
    M r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) {
            double v = j == 3 ? a.m[i * 4 + 3] : 0;
            for (int k = 0; k < 3; ++k) v += double(a.m[i * 4 + k]) * b.m[k * 4 + j];
            r.m[i * 4 + j] = float(v);
        }
    return r;
}

inline void Apply(const M &a, const float p[3], float out[3]) {
    float r[3];
    for (int i = 0; i < 3; ++i) r[i] = a.m[i * 4] * p[0] + a.m[i * 4 + 1] * p[1] + a.m[i * 4 + 2] * p[2] + a.m[i * 4 + 3];
    std::memcpy(out, r, sizeof r);
}

inline void ApplyDir(const M &a, const float d[3], float out[3]) {
    float r[3];
    for (int i = 0; i < 3; ++i) r[i] = a.m[i * 4] * d[0] + a.m[i * 4 + 1] * d[1] + a.m[i * 4 + 2] * d[2];
    std::memcpy(out, r, sizeof r);
}

// The inverse of an affine transform. False (and the identity) when its 3x3 can't be turned back.
inline bool Inverse(const M &a, M &out) {
    const float *m = a.m;
    const double c00 = double(m[5]) * m[10] - double(m[6]) * m[9], c01 = double(m[6]) * m[8] - double(m[4]) * m[10], c02 = double(m[4]) * m[9] - double(m[5]) * m[8];
    const double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    out = M();
    if (!std::isfinite(det) || std::fabs(det) < 1e-12) return false;
    const double inv[9] = {c00 / det, (double(m[2]) * m[9] - double(m[1]) * m[10]) / det, (double(m[1]) * m[6] - double(m[2]) * m[5]) / det,
                           c01 / det, (double(m[0]) * m[10] - double(m[2]) * m[8]) / det, (double(m[2]) * m[4] - double(m[0]) * m[6]) / det,
                           c02 / det, (double(m[1]) * m[8] - double(m[0]) * m[9]) / det, (double(m[0]) * m[5] - double(m[1]) * m[4]) / det};
    for (int i = 0; i < 3; ++i) {
        double t = 0;
        for (int k = 0; k < 3; ++k) out.m[i * 4 + k] = float(inv[i * 3 + k]), t -= inv[i * 3 + k] * m[k * 4 + 3];
        out.m[i * 4 + 3] = float(t);
    }
    return true;
}

inline bool Finite(const M &a) {
    for (float v : a.m)
        if (!std::isfinite(v) || std::fabs(v) > 1e6f) return false;
    return true;
}

// A turn of `yaw` radians about +y, `scale` times, at (x, y, z).
inline M YawAt(double yaw, double scale, double x, double y, double z) {
    const float c = float(std::cos(yaw) * scale), s = float(std::sin(yaw) * scale), k = float(scale);
    M r;
    const float v[12] = {c, 0, s, float(x), 0, k, 0, float(y), -s, 0, c, float(z)};
    std::memcpy(r.m, v, sizeof v);
    return r;
}

// GL's column-major 4x4 of it.
inline void ToGL(const M &a, float out[16]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 3; ++r) out[c * 4 + r] = a.m[r * 4 + c];
        out[c * 4 + 3] = c == 3 ? 1.f : 0.f;
    }
}

}  // namespace math34
