// When framespace begins a picture: just soon enough to be up for the display's next refresh, and one
// for each refresh. Begun at any old time (until 2026-12-11), one refresh in seven had no new one up in
// time and showed the last again, from where the eyes no longer were. Header only, no SteamVR or GPU (the tests use it).
#pragma once

#include "../hands/frametop/handtiming.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pace {

constexpr double kSpareS = 0.0015;   // how much sooner than it needs to be a picture is begun
constexpr double kEarlyS = 0.002;    // a tick this near to when one should begin begins it

class Pace {
public:
    // What SteamVR says of the display: V as it is at NOW (seconds, by any clock that's kept to),
    // and how many refreshes there have been; not known, when it doesn't say.
    void Now(double now, const handtiming::Vsync &v, uint64_t count, bool known) { at_ = now, v_ = v, count_ = count, known_ = known; }
    // Whether to begin a picture now, every EACH refreshes.
    bool Due(double now, int each) const {
        if (!known_) return now - drawnAt_ >= 0.9 * each / v_.hz;
        return Wait(now) <= kEarlyS && Refresh(now) >= drawn_ + uint64_t(each);
    }
    // One urgent correction can borrow a refresh at half rate. Never
    // borrow during severe overload or twice on successive eye changes.
    bool Priority(double now, double ms, bool urgent) const {
        return urgent && ms > 0 && ms <= 3 && now >= allowAt_ && Due(now,1);
    }
    void Prioritized(double now) { allowAt_ = now + .080; }
    // Seconds from NOW to the photons of a picture begun now.
    double Photons(double now) const { return known_ ? handtiming::Photons(Then(now), Takes()) : 0; }
    double Deadline(double now) const {
        return known_ ? now + handtiming::NextVsync(Then(now), Takes()) - handtiming::kComposeS : 0;
    }
    void Began(double now) { drawnAt_ = now, drawn_ = known_ ? Refresh(now) : 0; }
    // A picture's up, this long after it was begun.
    void Up(double took, bool late = false, uint64_t revision = 0) {
        eligible_ = late ? 0 : revision;
        ready_.Add(took);
        // Start earlier after a missed deadline without moving the pose
        // prediction or the compositor's deadline to a later refresh.
        lead_ = std::clamp(lead_ + (late ? .00035 : -.000025), 0., .0015);
    }
    // A delayed signal can only adjust the latest on-time picture once.
    // Use the same lead and decay as the local deadline controller.
    void Behind(uint64_t revision, double now) {
        if (!known_ || !revision || revision != eligible_ || now < drawnAt_ || now-drawnAt_ > .05) return;
        eligible_ = 0;
        lead_ = std::min(lead_ + .0002, .0015);
        ++advances_;
    }
    uint64_t advances() const { return advances_; }
    // Seconds from NOW to when to tick again, LONGEST at most: as a picture should begin, if it's by then.
    double Sleep(double now, double longest) const {
        if (!known_) return longest;
        const double wait = handtiming::Wake(Then(now), Takes() + kSpareS + lead_, kEarlyS) - kEarlyS / 2;
        return wait <= longest ? wait : std::min(longest, wait / 2);
    }

private:
    double Takes() const { return std::min(ready_.s, 0.8 / v_.hz); }
    handtiming::Vsync Then(double now) const {
        handtiming::Vsync v = v_;
        v.sinceS += now - at_;
        return v;
    }
    // Till a picture should begin: none at all just after one should have.
    double Wait(double now) const { return handtiming::Wake(Then(now), Takes() + kSpareS + lead_, -kSpareS - lead_); }
    // The refresh a picture begun now would be seen at.
    uint64_t Refresh(double now) const {
        const handtiming::Vsync v = Then(now);
        return count_ + uint64_t(std::llround((v.sinceS + handtiming::NextVsync(v, Takes())) * v.hz));
    }

    handtiming::Vsync v_;
    handtiming::Ready ready_;
    double allowAt_ = 0;
    double at_ = 0, drawnAt_ = -1, lead_ = 0;
    uint64_t count_ = 0, drawn_ = 0, eligible_ = 0, advances_ = 0;
    bool known_ = false;
};

}  // namespace pace
