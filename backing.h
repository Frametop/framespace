// What of the shared space is behind the wearer's hands, for ft-handview to draw them over
// (DESIGN.md, "Hands and depth"): with Room View on it draws a hand only where something hides
// the room's own picture of it (screens/handcontent.h). Outlines, as each eye sees them, of the
// things round the hands. No GPU or SteamVR calls (tests/backing-test.cpp).
#pragma once

#include "../conf/ftsock.h"
#include "../screens/handcontent.h"
#include "../screens/handcut.h"
#include "sheetplan.h"
#include "world.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace backing {

constexpr double kRound = 0.25;       // how far round a hand, in tangents from an eye: ft-handview's may be further on, and fatter
constexpr double kFlat = 0.0015;      // an outline's corner this near the line between its neighbours is none, in tangents
constexpr int64_t kEveryNs = 14'000'000;   // at most this often: for each of the hands' frames

// A mesh's outermost points (corners.h), by its handle; null when it's gone.
using Points = std::function<const std::vector<float> *(uint32_t mesh)>;

// The outlines of those of `draws` that are within kRound of one of `hands`, as `head`'s eyes see them, biggest first.
std::vector<handcontent::Outline> Outlines(const std::vector<handcut::Hand> &hands, const std::vector<world::Draw> &draws, const sheetplan::Head &head,
                                           const Points &points);

// Tells ft-handview. With nothing said for a second, what it was told is off.
class Teller {
public:
    ~Teller();
    bool Due(int64_t nowNs) const { return nowNs - askedNs_ >= kEveryNs; }
    void Tell(const std::vector<handcontent::Outline> &list, int64_t nowNs);

private:
    int fd_ = -1;
    ft_sock_log to_{FT_SOCK_HANDVIEW, 0, 0, 0};
    std::string last_;
    int64_t askedNs_ = INT64_MIN / 2, saidNs_ = INT64_MIN / 2;
};

}  // namespace backing
