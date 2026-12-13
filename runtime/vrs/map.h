// One attachment shared by two side-by-side viewports. VK_KHR_fragment_shading_rate
// encodes log2(width) in bits 2-3 and log2(height) in bits 0-1.
#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vrs {
class Map {
  public:
    const int w, h;
    std::vector<uint8_t> bytes;
    Map(int eyeWidth, int height) : w(eyeWidth / 8), h((height + 7) / 8) {
        if (eyeWidth < 8 || eyeWidth % 8 || height < 1) throw std::invalid_argument("unaligned stereo boundary");
        bytes.resize(2 * w * h, 5);
    }
    void Protect(int eye, int x, int y, int width, int height) {
        const int left = std::clamp(x, 0, w * 8) / 8, right = (std::clamp(x + width, 0, w * 8) + 7) / 8;
        const int top = std::clamp(y, 0, h * 8) / 8, bottom = (std::clamp(y + height, 0, h * 8) + 7) / 8;
        if (left >= right) return;
        for (int j = top; j < bottom; ++j) {
            auto row = bytes.begin() + (2 * j + eye) * w;
            std::fill(row + left, row + right, 0);
        }
    }
};
} // namespace vrs
