// A model's pictures and files (asset.h): PNG and JPEG with stb_image, halved to the protocol's
// largest side, and reading a file whole.
#include "asset.h"

#include <algorithm>
#include <cstdio>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 16384
#include "stb_image.h"

namespace ftasset {

namespace {

// Half the size each way: each pixel the mean of the four it covers, colour weighted by alpha so
// a see-through edge doesn't darken.
void Halve(Image &im) {
    const int w = im.width > 1 ? im.width / 2 : 1, h = im.height > 1 ? im.height / 2 : 1;
    std::vector<uint8_t> out(size_t(w) * size_t(h) * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            unsigned sum[4] = {}, byAlpha[3] = {}, n = 0;
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const int sx = 2 * x + dx, sy = 2 * y + dy;
                    if (sx >= im.width || sy >= im.height) continue;
                    const uint8_t *p = &im.rgba[(size_t(sy) * size_t(im.width) + size_t(sx)) * 4];
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                    for (int c = 0; c < 3; ++c) byAlpha[c] += unsigned(p[c]) * p[3];
                    ++n;
                }
            }
            uint8_t *o = &out[(size_t(y) * size_t(w) + size_t(x)) * 4];
            for (int c = 0; c < 3; ++c) o[c] = uint8_t(sum[3] ? (byAlpha[c] + sum[3] / 2) / sum[3] : (sum[c] + n / 2) / n);
            o[3] = uint8_t((sum[3] + n / 2) / n);
        }
    }
    im.width = w, im.height = h;
    im.rgba = std::move(out);
}

}  // namespace

bool DecodeImage(const uint8_t *data, size_t size, Image &out) {
    out.width = out.height = 0;
    out.rgba.clear();
    if (!data || size == 0 || size > size_t(1) << 30) return false;
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(data, int(size), &w, &h, &channels) || w < 1 || h < 1) return false;
    stbi_uc *pixels = stbi_load_from_memory(data, int(size), &w, &h, &channels, 4);
    if (!pixels) return false;
    out.width = w, out.height = h;
    out.rgba.assign(pixels, pixels + size_t(w) * size_t(h) * 4);
    stbi_image_free(pixels);
    while (out.width > kMaxSide || out.height > kMaxSide) Halve(out);
    return true;
}

void ShrinkTo(std::vector<Image> &images, size_t bytes) {
    for (;;) {
        size_t total = 0;
        Image *most = nullptr;
        for (Image &im : images) {
            total += im.rgba.size();
            if (!most || im.rgba.size() > most->rgba.size() || (im.rgba.size() == most->rgba.size() && most->srgb && !im.srgb)) most = &im;
        }
        if (total <= bytes || !most || (most->width <= 64 && most->height <= 64)) return;
        Halve(*most);
    }
}

bool ReadFile(const std::string &path, size_t limit, std::vector<uint8_t> &out) {
    out.clear();
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && out.size() <= limit) out.insert(out.end(), buf, buf + n);
    const bool ok = !std::ferror(f) && out.size() <= limit;
    std::fclose(f);
    return ok;
}

bool InsideFolder(const std::string &name) {
    if (name.empty() || name[0] == '/' || name.find('\\') != std::string::npos || name.find(':') != std::string::npos) return false;
    size_t start = 0;
    while (start <= name.size()) {
        const size_t end = std::min(name.find('/', start), name.size());
        if (name.compare(start, end - start, "..") == 0 && end - start == 2) return false;
        start = end + 1;
    }
    return true;
}

}  // namespace ftasset
