// What framespace's pictures were drawn for and what came of it (`--trace FILE`), to find out from a
// wearer's own session why something seemed to move: anchor.py reads it. A line a thing,
// times in seconds by CLOCK_MONOTONIC:
//
//   H t  12 numbers   the head (3x4, in the room), as it is
//   E t  6            where each eye is from the head, when that has changed: left's, right's
//   V t n toPhotons hz   the last vsync, its number, and seconds from one to its photons
//   D t aimed  12  6  stood changing  centre3 out3 width height
//                     a picture begun, for `aimed`: the head and eyes it's for, and its sheet
//   U t face changing a picture is up; which of the sheet's faces is seen (changeover.h)
//   C t  4 each       what's drawn, now and then: the middle of each thing and its size
//
// It has how someone's head moved in it, so it's for this user alone, and kept where the caller
// says. It stops at kMost.
#pragma once

#include "sheetplan.h"

#include <cstdio>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace trace {

constexpr long kMost = 32 << 20;   // bytes

class Trace {
public:
    ~Trace() {
        if (f_) std::fclose(f_);
    }
    bool Open(const std::string &path) {
        if (path.empty()) return true;
        const mode_t was = umask(077);
        f_ = std::fopen(path.c_str(), "w");
        umask(was);
        if (f_) std::setvbuf(f_, nullptr, _IOFBF, 1 << 16);
        return f_ != nullptr;
    }
    bool on() const { return f_ && std::ftell(f_) < kMost; }

    void Head(double t, const sheetplan::Head &h) {
        if (!on()) return;
        std::fprintf(f_, "H %.6f", t), Pose(h.pose), End();
        float eyes[6];
        for (int e = 0; e < 2; ++e)
            for (int r = 0; r < 3; ++r) eyes[e * 3 + r] = h.eyeToHead[e].m[r][3];
        bool same = true;
        for (int i = 0; i < 6; ++i) same = same && eyes[i] == eyes_[i], eyes_[i] = eyes[i];
        if (!same) std::fprintf(f_, "E %.6f", t), Eyes(h), End();
    }
    void Vsync(double t, unsigned long long n, double toPhotons, double hz) {
        if (!on() || n == vsync_) return;
        vsync_ = n, std::fprintf(f_, "V %.6f %llu %.5f %.3f\n", t, n, toPhotons, hz);
    }
    void Drawn(double t, double aimed, const sheetplan::Head &h, int stood, bool changing, const sheetplan::Plan *p) {
        if (!on()) return;
        std::fprintf(f_, "D %.6f %.6f", t, aimed), Pose(h.pose), Eyes(h), std::fprintf(f_, " %d %d", stood, changing);
        const sheetplan::Plan none, &q = p ? *p : none;
        for (const avatar::Vec &v : {q.centre, q.out}) std::fprintf(f_, " %.5f %.5f %.5f", v.x, v.y, v.z);
        std::fprintf(f_, " %.4f %.4f\n", q.width, q.height);
    }
    void Up(double t, int face, bool changing) {
        if (on()) std::fprintf(f_, "U %.6f %d %d\n", t, face, changing);
    }
    void Things(double t, const std::vector<world::Draw> &draws) {
        if (!on()) return;
        std::fprintf(f_, "C %.6f", t);
        for (const world::Draw &d : draws) {
            float mid[3], far[3];
            const float c[3] = {(d.lo[0] + d.hi[0]) / 2, (d.lo[1] + d.hi[1]) / 2, (d.lo[2] + d.hi[2]) / 2};
            math34::Apply(d.world, c, mid), math34::Apply(d.world, d.hi, far);
            const avatar::Vec to = avatar::Vec{far[0], far[1], far[2]} - avatar::Vec{mid[0], mid[1], mid[2]};
            std::fprintf(f_, " %.3f %.3f %.3f %.3f", mid[0], mid[1], mid[2], to.norm());
        }
        End();
    }

private:
    void Pose(const sheetplan::Pose &p) {
        for (const auto &row : p.m)
            for (float v : row) std::fprintf(f_, " %.6f", v);
    }
    void Eyes(const sheetplan::Head &h) {
        for (int e = 0; e < 2; ++e)
            for (int r = 0; r < 3; ++r) std::fprintf(f_, " %.6f", h.eyeToHead[e].m[r][3]);
    }
    void End() { std::fputc('\n', f_); }

    FILE *f_ = nullptr;
    float eyes_[6] = {};
    unsigned long long vsync_ = 0;
};

}  // namespace trace
