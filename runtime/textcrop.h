// A compact text layer can stay at native sheet resolution outside the gaze
// tile. The spare strip beside the two tiles fits one more stereo crop.
#pragma once

#include "cropplan.h"
#include <algorithm>

namespace focus {
constexpr int kTextWidth = 512, kTextHeight = 288, kTextFade = 16;
static_assert(2*kTileWidth + 2*kTextWidth <= 2*kBase && kTextHeight <= kTileHeight);

struct TextCrop {
    Crop eye[2]{};
    bool any() const { return eye[0].any() && eye[1].any(); }
};

// Prefer the layer with the largest area outside the sharp core in both
// eyes. Always select the same draw for both lenses, with independent bounds.
inline TextCrop TextRegion(const std::vector<world::Draw> &draws, const viewmath::Mat4 &left,
                           const viewmath::Mat4 &right, int w, int h, const Crop (&tiles)[2]) {
    TextCrop best;
    int score = 0;
    for (const auto &d : draws) {
        if (std::none_of(d.mats.begin(),d.mats.end(),[](const auto &m){return m.m.flags & FT_MAT_TEXT;})) continue;
        TextCrop candidate;
        int missing = 0;
        for (int e : {0,1}) {
            const auto b = Bounds(e ? right : left,w,h,d);
            // Bounds includes a four-pixel filter margin on either side.
            if (b.w <= 8 || b.h <= 8 || b.w + 2*kTextFade > kTextWidth || b.h + 2*kTextFade > kTextHeight) break;
            const auto &t = tiles[e];
            auto covered = [](int start, int size, int extent, int pos, int n) {
                constexpr int pad = kGuard + kFeather;
                const int lo = start ? start+pad : 0;
                const int hi = start+size == extent ? extent : start+size-pad;
                return std::max(0,std::min(pos+n,hi)-std::max(pos,lo));
            };
            missing += b.w*b.h - covered(t.x,t.w,w,b.x,b.w)*covered(t.y,t.h,h,b.y,b.h);
            const int x = std::max(0,b.x-kTextFade), y = std::max(0,b.y-kTextFade);
            candidate.eye[e] = {x,y,std::min(w,b.x+b.w+kTextFade)-x,std::min(h,b.y+b.h+kTextFade)-y};
        }
        if (candidate.any() && missing > score) best = candidate, score = missing;
    }
    return best;
}
}  // namespace focus
