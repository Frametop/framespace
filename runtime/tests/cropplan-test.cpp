#include "../textcrop.h"
#include "../../lib/draw/mirror.h"
#include <cassert>
#include <limits>

static double pixel(const viewmath::Mat4 &m, avatar::Vec p, int row, int size) {
    auto coord = [&](int r) { return m.m[r]*p.x + m.m[4+r]*p.y + m.m[8+r]*p.z + m.m[12+r]; };
    return (coord(row)/coord(3)+1)*size*.5;
}

int main() {
    using namespace focus;
    constexpr int w = 2560, h = 1776;
    mirror::Glass g;
    g.centre = {.12,.04,-1.25};
    g.right = {.8,0,.6}, g.up = {0,1,0}, g.out = {-.6,0,.8};
    g.width = 2.8, g.height = 1.7;
    for (double x : {-.032,.032}) {
        const avatar::Vec eye{x,0,0};
        viewmath::Mat4 full;
        assert(mirror::Window(g, eye, .03, 60, full));
        for (int i : {0,5,700,w-7,w-1}) for (int j : {0,793,h-1}) {
            auto at = g.centre + g.right*((double(i+.5)/w-.5)*g.width) - g.up*((double(j+.5)/h-.5)*g.height);
            const auto tile = Project(full,w,h,at);
            assert(tile.any() && tile.w <= kTileWidth && tile.h <= kTileHeight && tile.x+tile.w <= w && tile.y+tile.h <= h);
            assert(tile.x <= i && i < tile.x+tile.w && tile.y <= j && j < tile.y+tile.h);
            const auto m = Remap(full,w,h,tile);
            for (int a : {0,1,2,3}) assert(m.m[a*4+2] == full.m[a*4+2] && m.m[a*4+3] == full.m[a*4+3]);
            for (double depth : {.6,1.,1.7}) {
                const auto p = eye+(at-eye)*depth;
                assert(std::abs(pixel(m,p,0,tile.w)+tile.x-i-.5) < .002);
                assert(std::abs(pixel(m,p,1,tile.h)+tile.y-j-.5) < .002);
            }
        }
        assert(!Project(full,w,h,{0,0,2}).any());
        assert(!Project(full,w,h,{std::numeric_limits<double>::quiet_NaN(),0,0}).any());
        assert(!Project(full,0,h,g.centre).any());
    }
    auto panel = [](float depth) {
        world::Draw d{};
        d.world = math34::YawAt(0,1,0,0,-depth);
        d.lo[0] = d.lo[1] = -.5f;
        d.hi[0] = d.hi[1] = .5f;
        return d;
    };
    auto head = sheetplan::HeadAt({0,0,0},{0,0,-1});
    assert(Target(head,{panel(4),panel(.5),panel(-1)}).z == -.5);
    assert(Target(head,{panel(.5),panel(4)}).z == -.5);
    viewmath::Mat4 clip{};
    clip.m[11] = -1, clip.m[15] = 0;
    // One lens misses the original target. Both eyes must use the same
    // alternate object, even with the viewer facing off the sheet.
    auto right = clip;
    right.m[12] = .3;
    const avatar::Vec past{.9,0,-1}, centre{0,0,-2};
    assert(Project(clip,w,h,past).any() && !Project(right,w,h,past).any());
    const auto chosen = OnSheet(head,{panel(-1),panel(1)},clip,right,w,h,past,centre);
    assert(chosen.z == -1 && Project(clip,w,h,chosen).any() && Project(right,w,h,chosen).any());
    assert(OnSheet(head,{},clip,right,w,h,past,centre).z == -2);
    assert(OnSheet(head,{},clip,clip,w,h,past,centre).x == .9);
    auto box = Bounds(clip,w,h,panel(2));
    assert(box.x > 0 && box.x < 960 && box.x+box.w > 1600 && box.x+box.w < w);
    assert(Bounds(clip,w,h,panel(-1)).w == w);
    // One compact secondary crop for both eyes. The forward tile already
    // protects the central label. A missing projection cannot select a pair.
    const Crop tiles[] = {Project(clip,w,h,centre), Project(clip,w,h,centre)};
    assert(tiles[0].w == 768 && tiles[0].h == 644);
    auto label = panel(1);
    label.lo[0] = -.06f, label.hi[0] = .06f;
    label.lo[1] = -.03f, label.hi[1] = .03f;
    label.mats.resize(1);
    label.mats[0].m.flags = FT_MAT_TEXT;
    assert(!TextRegion({label},clip,clip,w,h,tiles).any());
    auto side = label;
    side.world.m[3] = .8f;
    assert(!TextRegion({side},clip,right,w,h,tiles).any());
    auto pair = TextRegion({label,side},clip,clip,w,h,tiles);
    assert(pair.any() && pair.eye[0].w <= kTextWidth && pair.eye[1].h <= kTextHeight);
    assert(pair.eye[0].x > tiles[0].x+tiles[0].w);
    side.mats[0].m.flags = 0;
    assert(!TextRegion({side},clip,clip,w,h,tiles).any());
    auto large = panel(1);
    large.mats = label.mats;
    assert(!TextRegion({large},clip,clip,w,h,tiles).any());
    for (int width : {1,13,1049,2560}) {
        int edge = 0;
        for (auto c : Occupied(clip,width,h,{panel(2),panel(-1)})) {
            if (!c.any()) continue;
            assert(c.x == edge && c.y == 0 && c.h == h);
            edge += c.w;
        }
        assert(edge == width);
    }
}
