// How framespace's sheet changes places (twosheets.h): the bookkeeping, with no SteamVR or GPU.
// It has two faces, each an overlay. One is seen. When it's wanted elsewhere, pictures for there
// go up on the other, too small to see, while the first goes on being drawn afresh where it is.
// Once SteamVR has surely taken the new one it takes over, and the first goes a frame later: a
// frame with both is hardly seen, and one with neither is a flash. A picture left standing
// meanwhile is as bad: it's only right from where the eyes were, and by the time another took
// its place a turning head saw everything leap, up to 4 degrees (2026-12-11).
#pragma once

#include <algorithm>

namespace changeover {

// What the two faces show, drew before (SteamVR may still be reading it) and are drawing.
constexpr int kBuffers = 6;
constexpr double kTaken = 0.040;   // seconds till SteamVR has surely taken what it was told: four frames
constexpr double kBoth = 0.014;    // how long both faces are seen: one frame at least

struct Face {
    int shown = -1, before = -1, drawing = -1;   // buffers
    bool has(int b) const { return b == shown || b == before || b == drawing; }
    bool any() const { return shown >= 0 || before >= 0 || drawing >= 0; }
};

class Changeover {
public:
    int seen() const { return seen_; }           // the face that's seen
    int other() const { return 1 - seen_; }
    const Face &face(int f) const { return face_[f]; }
    bool changing() const { return face_[other()].any(); }
    bool drawing() const { return face_[0].drawing >= 0 || face_[1].drawing >= 0; }

    // The buffer for a face's next picture, when it isn't drawing one.
    int Next(int f) {
        // SteamVR gives no release fence. Use the least recently drawn free
        // buffer, including the spare three between changes of plane.
        if (face_[f].drawing >= 0) return -1;
        int pick = -1;
        for (int i = 0; i < kBuffers; ++i)
            if (!retired_.has(i) && !face_[0].has(i) && !face_[1].has(i) && (pick < 0 || used_[i] < used_[pick])) pick = i;
        if (pick < 0) return -1;
        used_[pick] = ++sequence_;
        return face_[f].drawing = pick;
    }
    // Reserve first, before either face is drawn. A cleared spare may still
    // be in use by the compositor. It stays out of the free list for kTaken.
    bool Reserve(bool pair, double now) {
        if (drawing()) return false;
        if (now >= releaseAt_) retired_ = Face();
        if ((pair && retired_.any()) || Next(seen_) < 0) return false;
        if (pair && Next(other()) < 0) return face_[seen_].drawing = -1, false;
        return true;
    }
    void AbortSpare(double clearedAt) {
        retired_ = face_[other()];
        releaseAt_ = clearedAt + kTaken;
        Hidden();
    }
    double releaseAt() const { return releaseAt_; }

    // A face's picture is finished, and goes up.
    void Up(int f, double now) {
        Face &face = face_[f];
        if (f != seen_ && face.shown < 0) upAt_ = now;
        face.before = face.shown, face.shown = face.drawing, face.drawing = -1;
    }
    // The other face takes over now? True once, as it does.
    bool TakesOver(double now) {
        if (leaving_ || drawing() || face_[other()].shown < 0 || now - upAt_ < kTaken) return false;
        // Keep both buffers of the outgoing overlay reserved until it is hidden.
        seen_ = other(), leaving_ = true, leftAt_ = now;
        return true;
    }
    // The face it took over from goes now? True once, as it does.
    bool Goes(double now) {
        if (!leaving_ || now - leftAt_ < kBoth) return false;
        face_[other()] = Face(), leaving_ = false;
        return true;
    }
    // Neither is seen any more.
    void Hidden() {
        // A new scene can interrupt a draw before Show. Discard its
        // publication, keeping the last displayed buffers reserved.
        face_[seen_].drawing = -1;
        face_[other()] = Face();
        leaving_ = false;
    }

private:
    Face face_[2], retired_;
    double releaseAt_ = 0;
    unsigned long long used_[kBuffers] = {}, sequence_ = 0;
    int seen_ = 0;
    bool leaving_ = false;   // the other face is the one that was seen till now
    double upAt_ = 0, leftAt_ = 0;
};

}  // namespace changeover
