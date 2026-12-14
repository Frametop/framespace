// The drawn hands stopped at the shared space's things (handcontact.h).
#include "handcontact.h"

#include <algorithm>
#include <cmath>

namespace handcontact {

namespace {

struct V {
    double x = 0, y = 0, z = 0;
    V() = default;
    V(double a, double b, double c) : x(a), y(b), z(c) {}
    explicit V(const float p[3]) : x(p[0]), y(p[1]), z(p[2]) {}
    V operator+(const V &o) const { return {x + o.x, y + o.y, z + o.z}; }
    V operator-(const V &o) const { return {x - o.x, y - o.y, z - o.z}; }
    V operator*(double k) const { return {x * k, y * k, z * k}; }
    double dot(const V &o) const { return x * o.x + y * o.y + z * o.z; }
    V cross(const V &o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double len() const { return std::sqrt(dot(*this)); }
    V unit() const {
        const double l = len();
        return l > 1e-12 ? *this * (1 / l) : V{};
    }
};

// 3x4 by rows, applied to a point.
V Apply(const float m[12], const V &p) {
    return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
}

struct Tri {
    V a, b, c, n;   // in the room; n the outward face's
};

// The point of triangle t nearest p (Ericson, Real-Time Collision Detection, 5.1.5).
V Nearest(const Tri &t, const V &p) {
    const V ab = t.b - t.a, ac = t.c - t.a, ap = p - t.a;
    const double d1 = ab.dot(ap), d2 = ac.dot(ap);
    if (d1 <= 0 && d2 <= 0) return t.a;
    const V bp = p - t.b;
    const double d3 = ab.dot(bp), d4 = ac.dot(bp);
    if (d3 >= 0 && d4 <= d3) return t.b;
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return t.a + ab * (d1 / (d1 - d3));
    const V cp = p - t.c;
    const double d5 = ab.dot(cp), d6 = ac.dot(cp);
    if (d6 >= 0 && d5 <= d6) return t.c;
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return t.a + ac * (d2 / (d2 - d6));
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return t.b + (t.c - t.b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const double den = 1 / (va + vb + vc);
    return t.a + ab * (vb * den) + ac * (vc * den);
}

// How far, and which way, a ball at p of radius r is to go to be clear of the triangles: none (0)
// when it's clear, or further in than `deep` (it went through).
double Push(const std::vector<Tri> &tris, const V &p, double r, double deep, V &way) {
    double best = 1e9;
    const Tri *at = nullptr;
    V near;
    for (const Tri &t : tris) {
        const V q = Nearest(t, p);
        const double d = (p - q).len();
        if (d < best) best = d, at = &t, near = q;
    }
    if (!at) return 0;
    const V off = p - near;
    // inside: behind the nearest face (where that's an edge or corner, its faces agree enough)
    if (off.dot(at->n) < 0) {
        if (best > deep) return 0;
        way = best > 1e-9 ? (near - p).unit() : at->n;
        return best + r;
    }
    if (best >= r) return 0;
    way = best > 1e-9 ? off.unit() : at->n;
    return r - best;
}

// The triangles of `things` that could reach a ball round `mid` of radius `reach`.
std::vector<Tri> Near(const std::vector<handsolids::Thing> &things, const MeshOf &meshes, const V &mid, double reach, size_t most) {
    std::vector<Tri> out;
    constexpr uint32_t kWant = handsolids::kSolid | handsolids::kClosed;
    for (const handsolids::Thing &t : things) {
        if ((t.flags & kWant) != kWant) continue;
        if ((V(t.mid) - mid).len() > t.radius + reach) continue;
        const handsolids::Mesh *m = meshes(t.mesh);
        if (!m) continue;
        const size_t vertices = m->pos.size() / 3;
        for (size_t i = t.first; i + 2 < size_t(t.first) + t.count && i + 2 < m->idx.size(); i += 3) {
            const uint32_t ia = m->idx[i], ib = m->idx[i + 1], ic = m->idx[i + 2];
            if (ia >= vertices || ib >= vertices || ic >= vertices) continue;
            Tri tri;
            tri.a = Apply(t.world, V(&m->pos[ia * 3])), tri.b = Apply(t.world, V(&m->pos[ib * 3])), tri.c = Apply(t.world, V(&m->pos[ic * 3]));
            const V centre = (tri.a + tri.b + tri.c) * (1.0 / 3);
            const double round = std::max({(tri.a - centre).len(), (tri.b - centre).len(), (tri.c - centre).len()});
            if ((centre - mid).len() > round + reach) continue;
            if (t.flags & handsolids::kCut) {   // only what's in its box is there
                const V s = Apply(t.scene, centre);
                if (s.x < t.lo[0] || s.y < t.lo[1] || s.z < t.lo[2] || s.x > t.hi[0] || s.y > t.hi[1] || s.z > t.hi[2]) continue;
            }
            tri.n = (tri.b - tri.a).cross(tri.c - tri.a).unit();
            if (tri.n.len() < 0.5) continue;   // no area
            out.push_back(tri);
            if (out.size() >= most) return out;
        }
    }
    return out;
}

// p turned about `pivot` by the turn that takes unit `from` to unit `to`.
V Turn(const V &p, const V &pivot, const V &from, const V &to) {
    const V axis = from.cross(to);
    const double s = axis.len(), c = from.dot(to);
    if (s < 1e-9) return p;
    const V k = axis * (1 / s), v = p - pivot;
    return pivot + v * c + k.cross(v) * s + k * (k.dot(v) * (1 - c));
}

constexpr int kPalm[] = {0, 1, 5, 9, 13, 17};
constexpr int kFingers[5][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}, {13, 14, 15, 16}, {17, 18, 19, 20}};

handpose::Hand Bend(const handcut::Hand &h, const std::vector<handsolids::Thing> &things, const MeshOf &meshes, const Params &k) {
    handpose::Hand out;
    out.right = h.right ? 1 : 0;
    if (V(h.v).len() > k.fastMps) return out;
    V p[21];
    double r[21];
    V mid;
    for (int j = 0; j < 21; ++j) p[j] = V(h.p[j]), r[j] = std::max(0.004, double(h.radius[j]) * k.grow), mid = mid + p[j] * (1.0 / 21);
    double reach = 0;
    for (int j = 0; j < 21; ++j) reach = std::max(reach, (p[j] - mid).len() + r[j]);
    const std::vector<Tri> tris = Near(things, meshes, mid, reach + k.reachM, k.mostTriangles);
    if (tris.empty()) return out;

    // the palm, pushed out a little: its worst ball, a few times over
    V moved;
    for (int pass = 0; pass < 3; ++pass) {
        double worst = 0;
        V way;
        for (const int j : kPalm) {
            V w;
            const double by = Push(tris, p[j], r[j], k.deepM, w);
            if (by > worst) worst = by, way = w;
        }
        if (worst < 1e-4) break;
        V step = way * worst;
        const V total = moved + step;
        if (total.len() > k.palmMostM) step = total.unit() * k.palmMostM - moved;
        if (step.len() < 1e-5) break;
        moved = moved + step;
        for (V &q : p) q = q + step;
    }

    // a palm still in after that has gone through it: as tracked
    for (const int j : kPalm) {
        V w;
        if (Push(tris, p[j], r[j], k.deepM, w) > k.throughM) return out;
    }

    // each finger, from its knuckle out: the bone turned about the joint it hangs from till its middle
    // and its end are clear, and what's past it with it
    for (const auto &chain : kFingers)
        for (int b = 1; b < 4; ++b) {
            const int from = chain[b - 1], to = chain[b];
            for (int pass = 0; pass < 3; ++pass) {
                const V bone = p[to] - p[from];
                if (bone.len() < 1e-4) break;
                double worst = 0, at = 1;
                V way;
                for (const double t : {0.5, 1.0}) {
                    V w;
                    const double by = Push(tris, p[from] + bone * t, r[from] + (r[to] - r[from]) * t, k.deepM, w);
                    if (by > worst) worst = by, at = t, way = w;
                }
                if (worst < 1e-4) break;
                const V aim = (p[to] + way * (worst / at) - p[from]).unit(), was = bone.unit();
                for (int c = b; c < 4; ++c) p[chain[c]] = Turn(p[chain[c]], p[from], was, aim);
            }
        }

    float bent[21][3];
    for (int j = 0; j < 21; ++j) bent[j][0] = float(p[j].x), bent[j][1] = float(p[j].y), bent[j][2] = float(p[j].z);
    handpose::Hand moves;
    moves.right = out.right;
    if (!handpose::Moves(h.p, bent, moves)) return out;
    for (int j = 0; j < 21; ++j) {
        const double d = std::sqrt(double(moves.d[j][0]) * moves.d[j][0] + double(moves.d[j][1]) * moves.d[j][1] + double(moves.d[j][2]) * moves.d[j][2]);
        if (d > handpose::kMostM) return out;   // (something's wrong: drawn as tracked)
        moves.contacts += d > 0.0005;
    }
    if (!moves.contacts) return out;
    return moves;
}

}  // namespace

std::vector<handpose::Hand> Solve(const std::vector<handcut::Hand> &hands, const std::vector<handsolids::Thing> &things, const MeshOf &meshes,
                                  const Params &k) {
    std::vector<handpose::Hand> out;
    bool sides[2] = {false, false};
    for (const handcut::Hand &h : hands) {
        if (sides[h.right ? 1 : 0]) continue;
        sides[h.right ? 1 : 0] = true;
        out.push_back(Bend(h, things, meshes, k));
    }
    return out;
}

}  // namespace handcontact
