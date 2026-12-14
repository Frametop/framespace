// handcontact.h and ../hands/solids/handpose.h: a drawn hand bent to stop at the space's things.
#include "../handcontact.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) ++failures, std::printf("%s:%d: %s\n", __FILE__, __LINE__, #c); \
    } while (0)

// A box from lo to hi, its faces' triangles turned to face out.
static handsolids::Mesh Box(const float lo[3], const float hi[3]) {
    handsolids::Mesh m;
    for (int c = 0; c < 8; ++c)
        for (int i = 0; i < 3; ++i) m.pos.push_back(c >> i & 1 ? hi[i] : lo[i]);
    const float mid[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
    for (int axis = 0; axis < 3; ++axis)
        for (int side = 0; side < 2; ++side) {
            const int u = (axis + 1) % 3, v = (axis + 2) % 3;
            uint32_t q[4];
            for (int k = 0; k < 4; ++k) {
                const int bu = k == 1 || k == 2, bv = k >= 2;
                q[k] = uint32_t(side << axis | bu << u | bv << v);
            }
            for (const auto &t : {std::array<uint32_t, 3>{q[0], q[1], q[2]}, std::array<uint32_t, 3>{q[0], q[2], q[3]}}) {
                const float *a = &m.pos[t[0] * 3], *b = &m.pos[t[1] * 3], *c = &m.pos[t[2] * 3];
                const float e[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, f[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                const float n[3] = {e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]};
                const float out = n[0] * (a[0] - mid[0]) + n[1] * (a[1] - mid[1]) + n[2] * (a[2] - mid[2]);
                if (out > 0) m.idx.insert(m.idx.end(), {t[0], t[1], t[2]});
                else m.idx.insert(m.idx.end(), {t[0], t[2], t[1]});
            }
        }
    return m;
}

static handsolids::Thing Placed(uint32_t mesh, const handsolids::Mesh &m, uint32_t flags = handsolids::kSolid | handsolids::kClosed) {
    handsolids::Thing t;
    t.mesh = mesh, t.first = 0, t.count = uint32_t(m.idx.size()), t.flags = flags;
    t.world[0] = t.world[5] = t.world[10] = 1;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (size_t i = 0; i < m.pos.size(); ++i) lo[i % 3] = std::fmin(lo[i % 3], m.pos[i]), hi[i % 3] = std::fmax(hi[i % 3], m.pos[i]);
    for (int i = 0; i < 3; ++i) t.mid[i] = (lo[i] + hi[i]) / 2;
    t.radius = std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2])) / 2;
    return t;
}

// How far p is outside the box (less than 0: inside).
static double Outside(const float lo[3], const float hi[3], const float p[3]) {
    double out = 0, in = -1e9;
    for (int i = 0; i < 3; ++i) {
        const double d = std::fmax(lo[i] - p[i], p[i] - hi[i]);
        out += d > 0 ? d * d : 0, in = std::fmax(in, d);
    }
    return out > 0 ? std::sqrt(out) : in;
}

// A right hand, flat at y = 0, its fingers along -z, its joints 8 mm balls.
static handcut::Hand Flat() {
    handcut::Hand h{};
    h.right = true, h.fit = true;
    const float base[5][2] = {{-0.03f, -0.03f}, {-0.03f, -0.09f}, {-0.01f, -0.09f}, {0.01f, -0.09f}, {0.03f, -0.085f}};
    for (int i = 0; i < 3; ++i) h.p[0][i] = 0;
    for (int f = 0; f < 5; ++f)
        for (int k = 0; k < 4; ++k) {
            float *p = h.p[1 + f * 4 + k];
            p[0] = base[f][0] - (f == 0 ? 0.02f * k : 0), p[1] = 0, p[2] = base[f][1] - 0.025f * k;
        }
    for (float &r : h.radius) r = 0.008f;
    return h;
}

static double Length(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// The hand with its moves laid on.
static handcut::Hand Bent(handcut::Hand h, const handpose::Hand &moves) {
    CHECK(handpose::Bend(moves.d, 1, h.p));
    return h;
}

static void none() {
    const handcut::Hand h = Flat();
    std::map<uint32_t, handsolids::Mesh> meshes;
    const handcontact::MeshOf of = [&](uint32_t m) { return meshes.count(m) ? &meshes[m] : nullptr; };
    const auto out = handcontact::Solve({h}, {}, of);
    CHECK(out.size() == 1 && out[0].right == 1 && out[0].contacts == 0);
    // a box well clear of it
    const float lo[3] = {-0.1f, -0.3f, -0.3f}, hi[3] = {0.1f, -0.1f, 0.1f};
    meshes[7] = Box(lo, hi);
    CHECK(handcontact::Solve({h}, {Placed(7, meshes[7])}, of)[0].contacts == 0);
}

// A fingertip pressed into a box's top stops on it, its bones as long as they were.
static void fingertip() {
    handcut::Hand h = Flat();
    const float lo[3] = {-0.15f, -0.2f, -0.3f}, hi[3] = {0.15f, -0.03f, -0.11f};
    std::map<uint32_t, handsolids::Mesh> meshes{{3, Box(lo, hi)}};
    const handcontact::MeshOf of = [&](uint32_t m) { return meshes.count(m) ? &meshes[m] : nullptr; };
    const float x = h.p[5][0];
    const float down[3][3] = {{x, -0.015f, -0.11f}, {x, -0.04f, -0.125f}, {x, -0.06f, -0.13f}};
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 3; ++i) h.p[6 + k][i] = down[k][i];
    CHECK(Outside(lo, hi, h.p[8]) < 0);
    const auto out = handcontact::Solve({h}, {Placed(3, meshes[3])}, of);
    CHECK(out.size() == 1 && out[0].contacts > 0);
    const handcut::Hand b = Bent(h, out[0]);
    for (int j = 6; j <= 8; ++j) CHECK(Outside(lo, hi, b.p[j]) > 0.008 - 0.002);
    for (int j = 6; j <= 8; ++j) CHECK(std::fabs(Length(b.p[j], b.p[j - 1]) - Length(h.p[j], h.p[j - 1])) < 1e-4);
    // the other fingers and the palm, clear of it, stay
    for (const int j : {0, 5, 9, 12, 16, 20}) CHECK(Length(b.p[j], h.p[j]) < 1e-5);
}

// A fist closed through a 3 cm bar wraps it instead.
static void fist() {
    handcut::Hand h = Flat();
    const float lo[3] = {-0.1f, -0.035f, -0.165f}, hi[3] = {0.1f, -0.005f, -0.135f};
    std::map<uint32_t, handsolids::Mesh> meshes{{4, Box(lo, hi)}};
    const handcontact::MeshOf of = [&](uint32_t m) { return meshes.count(m) ? &meshes[m] : nullptr; };
    for (const int f : {1, 2, 3}) {   // index, middle, ring: curled under, through it
        const float x = h.p[1 + f * 4][0];
        const float curl[3][3] = {{x, -0.012f, -0.125f}, {x, -0.035f, -0.145f}, {x, -0.045f, -0.125f}};
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < 3; ++i) h.p[2 + f * 4 + k][i] = curl[k][i];
    }
    const auto out = handcontact::Solve({h}, {Placed(4, meshes[4])}, of);
    CHECK(out[0].contacts > 0);
    const handcut::Hand b = Bent(h, out[0]);
    for (const int f : {1, 2, 3})
        for (int k = 1; k <= 3; ++k) {
            const int j = 1 + f * 4 + k;
            CHECK(Outside(lo, hi, b.p[j]) > 0.008 - 0.002);
            CHECK(std::fabs(Length(b.p[j], b.p[j - 1]) - Length(h.p[j], h.p[j - 1])) < 1e-4);
        }
}

// A palm resting in a table top is pushed up out of it, but only so far.
static void palm() {
    handcut::Hand h = Flat();
    const float lo[3] = {-0.3f, -0.3f, -0.3f}, hi[3] = {0.3f, 0.004f, 0.3f};
    std::map<uint32_t, handsolids::Mesh> meshes{{5, Box(lo, hi)}};
    const handcontact::MeshOf of = [&](uint32_t m) { return meshes.count(m) ? &meshes[m] : nullptr; };
    auto out = handcontact::Solve({h}, {Placed(5, meshes[5])}, of);
    handcut::Hand b = Bent(h, out[0]);
    CHECK(out[0].contacts > 0 && b.p[0][1] > 0.004 + 0.008 - 0.001 && b.p[0][1] < 0.0125);
    // further in, at most palmMostM
    handcut::Hand in = h;
    for (auto &j : in.p) j[1] -= 0.012f;
    out = handcontact::Solve({in}, {Placed(5, meshes[5])}, of);
    b = Bent(in, out[0]);
    CHECK(out[0].contacts > 0 && std::fabs((b.p[0][1] - in.p[0][1]) - 0.02) < 1e-3);
    // and further than that, it's gone through: as tracked
    for (auto &j : in.p) j[1] -= 0.02f;
    CHECK(handcontact::Solve({in}, {Placed(5, meshes[5])}, of)[0].contacts == 0);
}

// Left as tracked: a fast hand, one far through (gone through), and a two-sided thing (no inside).
static void passed() {
    handcut::Hand h = Flat();
    const float lo[3] = {-0.3f, -0.3f, -0.3f}, hi[3] = {0.3f, 0.004f, 0.3f};
    std::map<uint32_t, handsolids::Mesh> meshes{{5, Box(lo, hi)}};
    const handcontact::MeshOf of = [&](uint32_t m) { return meshes.count(m) ? &meshes[m] : nullptr; };
    h.v[0] = 2.5f;
    CHECK(handcontact::Solve({h}, {Placed(5, meshes[5])}, of)[0].contacts == 0);
    h.v[0] = 0;
    CHECK(handcontact::Solve({h}, {Placed(5, meshes[5], handsolids::kSolid)}, of)[0].contacts == 0);
    CHECK(handcontact::Solve({h}, {Placed(5, meshes[5], handsolids::kClosed)}, of)[0].contacts == 0);
    for (auto &j : h.p) j[1] -= 0.1f;
    CHECK(handcontact::Solve({h}, {Placed(5, meshes[5])}, of)[0].contacts == 0);
    // an unknown mesh, likewise
    CHECK(handcontact::Solve({Flat()}, {Placed(9, meshes[5])}, of)[0].contacts == 0);
}

// The moves go with the hand: laid on it turned and moved, they bend it the same way.
static void moves() {
    handcut::Hand h = Flat();
    float bent[21][3];
    for (int j = 0; j < 21; ++j)
        for (int i = 0; i < 3; ++i) bent[j][i] = h.p[j][i] + (j == 8 ? (i == 1 ? 0.01f : 0.f) : 0.f);
    handpose::Hand m;
    CHECK(handpose::Moves(h.p, bent, m));
    // a quarter turn about z, and a step
    handcut::Hand t = h;
    for (int j = 0; j < 21; ++j) t.p[j][0] = -h.p[j][1] + 0.5f, t.p[j][1] = h.p[j][0] + 1, t.p[j][2] = h.p[j][2];
    CHECK(handpose::Bend(m.d, 1, t.p));
    CHECK(std::fabs(t.p[8][0] - (-(h.p[8][1] + 0.01f) + 0.5f)) < 1e-5 && std::fabs(t.p[8][1] - (h.p[8][0] + 1)) < 1e-5);
    CHECK(std::fabs(t.p[7][0] - (-h.p[7][1] + 0.5f)) < 1e-6);
    // half of it
    handcut::Hand half = h;
    CHECK(handpose::Bend(m.d, 0.5f, half.p) && std::fabs(half.p[8][1] - 0.005f) < 1e-6);
    // a squashed hand has no frame
    handcut::Hand flat{};
    CHECK(!handpose::Bend(m.d, 1, flat.p));
}

static void wire() {
    handpose::Hand a;
    a.right = 1, a.contacts = 2, a.d[8][1] = 0.01f;
    const std::string msg = handpose::Encode(7, 123, {a});
    handpose::Head head;
    std::vector<handpose::Hand> out;
    CHECK(handpose::Decode(msg.data(), msg.size(), &head, &out) && head.session == 7 && head.ns == 123 && out.size() == 1 && out[0].d[8][1] == 0.01f);
    CHECK(!handpose::Decode(msg.data(), msg.size() - 1, &head, &out));
    // too far, both the same side, or not one
    handpose::Hand far = a;
    far.d[3][0] = 0.5f;
    std::string bad = handpose::Encode(7, 1, {far});
    CHECK(!handpose::Decode(bad.data(), bad.size(), &head, &out));
    bad = handpose::Encode(7, 1, {a, a});
    CHECK(!handpose::Decode(bad.data(), bad.size(), &head, &out));
    handpose::Hand odd = a;
    odd.right = 3;
    bad = handpose::Encode(7, 1, {odd});
    CHECK(!handpose::Decode(bad.data(), bad.size(), &head, &out));
    handpose::Hand nan = a;
    nan.d[0][0] = std::nanf("");
    bad = handpose::Encode(7, 1, {nan});
    CHECK(!handpose::Decode(bad.data(), bad.size(), &head, &out));
    // and none is a list
    const std::string empty = handpose::Encode(7, 1, {});
    CHECK(handpose::Decode(empty.data(), empty.size(), &head, &out) && out.empty());
    CHECK(!handpose::Is("solids ", 8));
}

int main() {
    none();
    fingertip();
    fist();
    palm();
    passed();
    moves();
    wire();
    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
