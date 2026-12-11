// What of the shared space is behind the wearer's hands (backing.h).
#include "backing.h"

#include <unistd.h>

#include <algorithm>
#include <cmath>

namespace backing {

namespace {

using avatar::Vec;
using handcontent::Outline;
using sheetplan::Look;
using sheetplan::Rect;

// A point as an eye sees it, in tangents, and where in the room it is.
struct Seen {
    double x, y;
    float at[3];
};
using Shape = std::vector<Seen>;   // convex, anticlockwise

double Turn(const Seen &a, const Seen &b, const Seen &c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

// The convex outline of some points (Andrew's monotone chain).
Shape Hull(Shape p) {
    std::sort(p.begin(), p.end(), [](const Seen &a, const Seen &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    if (p.size() < 3) return {};
    Shape h(2 * p.size());
    size_t n = 0;
    auto add = [&](const Seen &s, size_t least) {
        while (n >= least && Turn(h[n - 2], h[n - 1], s) <= 1e-12) --n;
        h[n++] = s;
    };
    for (const Seen &s : p) add(s, 2);
    const size_t under = n + 1;
    for (size_t i = p.size() - 1; i-- > 0;) add(p[i], under);
    h.resize(n - 1);
    return h;
}

// Without the corners that hardly stand out, the least first.
void Plain(Shape &h) {
    while (h.size() > 3) {
        size_t least = 0;
        double out = 1e9;
        for (size_t i = 0; i < h.size(); ++i) {
            const Seen &a = h[(i + h.size() - 1) % h.size()], &b = h[(i + 1) % h.size()];
            const double d = std::fabs(Turn(a, h[i], b)) / std::max(std::hypot(b.x - a.x, b.y - a.y), 1e-9);
            if (d < out) out = d, least = i;
        }
        if (out > kFlat) break;
        h.erase(h.begin() + long(least));
    }
}

double Area(const Shape &h) {
    double a = 0;
    for (size_t i = 1; i + 1 < h.size(); ++i) a += Turn(h[0], h[i], h[i + 1]);
    return a / 2;
}

bool Inside(const Shape &in, const Shape &h) {
    for (size_t i = 0; i < h.size(); ++i) {
        const Seen &a = h[i], &b = h[(i + 1) % h.size()];
        const double slack = kFlat * std::hypot(b.x - a.x, b.y - a.y);
        for (const Seen &s : in)
            if (Turn(a, b, s) < -slack) return false;
    }
    return true;
}

// A thing's outermost points in the room, cut to its scene.
std::vector<float> InRoom(const world::Draw &d, const std::vector<float> &own) {
    std::vector<float> out(own.size());
    math34::M back;
    const bool cut = d.clipLo[0] > -1e29f && math34::Inverse(d.sceneInverse, back);
    for (size_t i = 0; i + 2 < own.size(); i += 3) {
        math34::Apply(d.world, &own[i], &out[i]);
        if (!cut) continue;
        float p[3], q[3];
        math34::Apply(d.sceneInverse, &out[i], p);
        for (int k = 0; k < 3; ++k) q[k] = std::min(std::max(p[k], d.clipLo[k]), d.clipHi[k]);
        if (p[0] != q[0] || p[1] != q[1] || p[2] != q[2]) math34::Apply(back, q, &out[i]);
    }
    return out;
}

Vec From(const Look &look, int e, const float p[3]) {
    const Vec v = Vec{p[0], p[1], p[2]} - look.eye[e];
    return {v.dot(look.right), v.dot(look.up), v.dot(look.ahead)};
}

// A thing's outline to an eye. One that comes round behind it: what the lens takes in of it.
Shape Outlined(const std::vector<float> &room, const Rect &box, const Look &look, int e) {
    Shape p;
    for (size_t i = 0; i + 2 < room.size(); i += 3) {
        const Vec v = From(look, e, &room[i]);
        if (v.z < sheetplan::kClip) {
            Shape whole;
            for (const auto &c : {Vec{box.x0, box.y0, 1}, Vec{box.x1, box.y0, 1}, Vec{box.x1, box.y1, 1}, Vec{box.x0, box.y1, 1}}) {
                const Vec at = look.eye[e] + look.ahead + look.right * c.x + look.up * c.y;
                whole.push_back({c.x, c.y, {float(at.x), float(at.y), float(at.z)}});
            }
            return whole;
        }
        p.push_back({v.x / v.z, v.y / v.z, {room[i], room[i + 1], room[i + 2]}});
    }
    Shape h = Hull(std::move(p));
    Plain(h);
    return h;
}

}  // namespace

std::vector<Outline> Outlines(const std::vector<handcut::Hand> &hands, const std::vector<world::Draw> &draws, const sheetplan::Head &head, const Points &points) {
    const Look look(head);
    struct Found {
        Shape shape;
        double area;
    };
    std::vector<Found> found;
    for (int e = 0; e < 2; ++e) {
        std::vector<Rect> round;
        for (const handcut::Hand &h : hands) {
            Rect r;
            for (const auto &joint : h.p) {
                const Vec v = From(look, e, joint);
                if (v.z > sheetplan::kClip) r.Take(v.x / v.z, v.y / v.z);
            }
            if (r.x1 >= r.x0) round.push_back({r.x0 - kRound, r.x1 + kRound, r.y0 - kRound, r.y1 + kRound});
        }
        std::vector<Found> mine;
        for (const world::Draw &d : draws) {
            if (d.opacity < 0.02f) continue;
            const sheetplan::Sight s(d, look, e, sheetplan::Lens(head, e, sheetplan::kMargin));
            if (!s.some()) continue;
            if (std::none_of(round.begin(), round.end(), [&](const Rect &r) { return s.box.x0 < r.x1 && s.box.x1 > r.x0 && s.box.y0 < r.y1 && s.box.y1 > r.y0; })) continue;
            const std::vector<float> *own = points(d.mesh);
            if (!own) continue;
            Found f{Outlined(InRoom(d, *own), s.box, look, e), 0};
            f.area = Area(f.shape);
            if (f.shape.size() >= 3 && f.area > kFlat * kFlat) mine.push_back(std::move(f));
        }
        // what's all inside another adds nothing: a window's words, on its glass
        std::sort(mine.begin(), mine.end(), [](const Found &a, const Found &b) { return a.area > b.area; });
        const size_t before = found.size();
        for (Found &f : mine) {
            bool in = false;
            for (size_t i = before; i < found.size() && !in; ++i) in = Inside(f.shape, found[i].shape);
            if (!in) found.push_back(std::move(f));
        }
    }
    std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.area > b.area; });
    std::vector<Outline> out;
    for (const Found &f : found) {
        Outline o;
        for (const Seen &s : f.shape) o.insert(o.end(), s.at, s.at + 3);
        out.push_back(std::move(o));
    }
    return out;
}

Teller::~Teller() {
    if (fd_ >= 0) close(fd_);
}

void Teller::Tell(const std::vector<Outline> &list, int64_t nowNs) {
    askedNs_ = nowNs;
    std::string msg = handcontent::Encode(list);
    const bool old = nowNs - saidNs_ >= handcontent::kSameMs * 1'000'000;
    if (msg == last_ && (!old || list.empty())) return;   // (nothing there is said once)
    if (fd_ < 0) fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    ft_sock_send_logged(fd_, &to_, msg.data(), msg.size(), MSG_DONTWAIT);
    last_ = std::move(msg), saidNs_ = nowNs;
}

}  // namespace backing
