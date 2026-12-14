// SteamVR's hands as the shared space takes them (hands/steamvr/): a skeleton's bones as joints in
// the head frame, pinches found from them, and both as the feed, read back through the one way
// hands come in (runtime/handsin.h). No SteamVR or GPU.
#include "../../hands/steamvr/bones.h"
#include "../../hands/steamvr/feed.h"
#include "../handsin.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

using steamhands::Bone;
using steamhands::Quat;

static constexpr int64_t kMs = 1'000'000;

// A pose turned by yaw (about +y, degrees) and moved to (x, y, z).
static handcut::Mat yawed(double degrees, float x, float y, float z) {
    handcut::Mat m{};
    const double c = std::cos(degrees * M_PI / 180), s = std::sin(degrees * M_PI / 180);
    m.m[0][0] = float(c), m.m[0][2] = float(s), m.m[1][1] = 1, m.m[2][0] = float(-s), m.m[2][2] = float(c);
    m.m[0][3] = x, m.m[1][3] = y, m.m[2][3] = z;
    return m;
}

static bool near(const float a[3], double x, double y, double z, double tol = 1e-5) {
    return std::fabs(a[0] - x) < tol && std::fabs(a[1] - y) < tol && std::fabs(a[2] - z) < tol;
}

// Where a joint's own axis points, in the frame its turn is given in.
static void axis(const fh_joint_t &j, double x, double y, double z, double out[3]) {
    const double v[3] = {x, y, z};
    steamhands::Rotate(Quat{j.q[0], j.q[1], j.q[2], j.q[3]}, v, out);
}

// A flat hand in model space, as SteamVR lays one out: its fingers along -z from the wrist at the
// device, its bones' own axis along the finger (-X on a right hand, +X on a left one), its thumb
// tip `gap` from its index tip.
static void flat(bool right, double gap, Bone bones[steamhands::kBones]) {
    // a bone frame whose x axis (right: -x) runs along model -z, and whose y axis is the model's
    const Quat along = right ? steamhands::AxisAngle(0, 1, 0, -90) : steamhands::AxisAngle(0, 1, 0, 90);
    for (int b = 0; b < steamhands::kBones; ++b) bones[b].q = along;
    const double side = right ? 1 : -1;
    for (int f = 0; f < 4; ++f) {      // index .. little: its metacarpal, then four more
        const int first = 6 + 5 * f;
        const double x = side * (-0.03 + 0.02 * f);
        for (int i = 0; i < 5; ++i) bones[first + i].p[0] = x, bones[first + i].p[2] = i == 0 ? -0.02 : -0.09 - 0.025 * (i - 1);
    }
    for (int i = 0; i < 4; ++i) bones[2 + i].p[0] = side * -0.05, bones[2 + i].p[2] = -0.02 - 0.03 * i;
    // the thumb's tip beside the index's
    bones[5].p[0] = bones[10].p[0] - side * gap, bones[5].p[2] = bones[10].p[2];
}

static void joints() {
    check("the wrist, the thumb from its metacarpal, each finger from its knuckle to its tip",
          steamhands::kLandmarkBone[0] == 1 && steamhands::kLandmarkBone[1] == 2 && steamhands::kLandmarkBone[4] == 5 &&
              steamhands::kLandmarkBone[5] == 7 && steamhands::kLandmarkBone[8] == 10 && steamhands::kLandmarkBone[17] == 22 &&
              steamhands::kLandmarkBone[20] == 25);

    // the head at 1.6 m turned 90 degrees left (its forward, -z, is the room's -x); the hand's device
    // 40 cm in front of it and 20 cm below, facing the same way
    const handcut::Mat head = yawed(90, 0, 1.6f, 0), device = yawed(90, -0.4f, 1.4f, 0);
    for (int right = 0; right < 2; ++right) {
        Bone bones[steamhands::kBones];
        flat(right, 0.08, bones);
        fh_joint_t out[21];
        steamhands::JointsInHead(bones, right, device, head, out);
        check(right ? "a right hand's wrist is where its device is, in the head's frame" : "a left hand's wrist is where its device is, in the head's frame",
              near(out[0].p, 0, -0.2, -0.4));
        check("...and its index tip ahead of it", near(out[8].p, (right ? 1 : -1) * -0.03, -0.2, -0.4 - 0.165));
        double tip[3], back[3];
        axis(out[6], 0, 0, -1, tip);
        check("...a finger joint's -Z runs along its bone, toward the tip", std::fabs(tip[0]) < 1e-6 && std::fabs(tip[1]) < 1e-6 && tip[2] < -0.999);
        axis(out[6], 0, 1, 0, back);
        check("...and its +Y is the bone's own, turned with the hand", std::fabs(back[0]) < 1e-6 && std::fabs(std::fabs(back[1]) - 1) < 1e-6);
        const double n = std::sqrt(double(out[0].q[0]) * out[0].q[0] + double(out[0].q[1]) * out[0].q[1] + double(out[0].q[2]) * out[0].q[2] + double(out[0].q[3]) * out[0].q[3]);
        check("...every turn is a turn", std::fabs(n - 1) < 1e-5);
    }

    // the wrist's turn is Monado's, not the fingers'
    const Quat f = steamhands::FingerTurn(true), w = steamhands::WristTurn(true);
    check("the wrist has its own fixed turn", std::fabs(f.x * w.x + f.y * w.y + f.z * w.z + f.w * w.w) < 0.99);
}

static void pinches() {
    steamhands::Pinch p;
    const float at[3] = {0, -0.2f, -0.4f}, later[3] = {0.1f, -0.2f, -0.4f};
    p.Tick(true, 7, 0.06f, at, 10 * kMs);
    check("an open hand doesn't pinch", !(p.slot().flags & FH_PINCH_DOWN) && (p.slot().flags & FH_PINCH_TRACKED) && p.slot().begins == 0);
    p.Tick(true, 7, 0.03f, at, 20 * kMs);
    check("...nor one half closed", !(p.slot().flags & FH_PINCH_DOWN));
    p.Tick(true, 7, 0.015f, at, 30 * kMs);
    check("the tips together begin a pinch", (p.slot().flags & FH_PINCH_DOWN) && p.slot().begins == 1 && p.slot().begin_ns == uint64_t(30 * kMs) && p.slot().hand_id == 7);
    p.Tick(true, 7, 0.035f, later, 40 * kMs);
    check("...which holds as they part a little", (p.slot().flags & FH_PINCH_DOWN) && p.slot().ends == 0);
    check("...and says where it began and where it is", near(p.slot().begin_point, 0, -0.2, -0.4) && near(p.slot().point, 0.1, -0.2, -0.4));
    p.Tick(true, 7, 0.05f, later, 50 * kMs);
    check("...and ends as they open", !(p.slot().flags & FH_PINCH_DOWN) && !(p.slot().flags & FH_PINCH_LOST) && p.slot().ends == 1 && p.slot().end_ns == uint64_t(50 * kMs));

    p.Tick(true, 7, 0.01f, at, 60 * kMs);
    p.Tick(false, 7, 0, at, 100 * kMs);
    check("a pinching hand out of sight a moment still pinches", (p.slot().flags & FH_PINCH_DOWN) && !(p.slot().flags & FH_PINCH_TRACKED));
    p.Tick(false, 7, 0, at, 400 * kMs);
    check("...and has let go once it stays away", !(p.slot().flags & FH_PINCH_DOWN) && (p.slot().flags & FH_PINCH_LOST) && p.slot().begins == 2 && p.slot().ends == 2);
}

// A reading of one flat right hand 40 cm ahead of the head, as SteamVR would give it.
static steamhands::Reading reading(const handcut::Mat &head, double gap, bool left = false) {
    steamhands::Reading r;
    handcut::Mat device = head;
    const float ahead[3] = {0, -0.2f, -0.4f};
    for (int i = 0; i < 3; ++i) device.m[i][3] += head.m[i][0] * ahead[0] + head.m[i][1] * ahead[1] + head.m[i][2] * ahead[2];
    for (int s = left ? 0 : 1; s < 2; ++s) {
        Bone bones[steamhands::kBones];
        flat(s == 1, gap, bones);
        if (left && s == 1) continue;
        steamhands::JointsInHead(bones, s == 1, device, head, r.side[s].joint);
        r.side[s].tracked = true;
    }
    return r;
}

static void feed() {
    const handcut::Mat head = yawed(30, 0.5f, 1.6f, -0.2f);
    steamhands::Feed feed;
    feed.Build(reading(head, 0.08), uint64_t(1000 * kMs));
    const fh_hands_v2_t &h = feed.hands();
    check("the feed is the tracker's own format", !std::memcmp(h.v1.magic, FH_HANDS_MAGIC, 8) && h.v1.version == 2 && h.v1.size == sizeof h && h.v1.nhands == 1);
    check("...with a right hand and its skeleton",
          (h.v1.hands[0].flags & FH_HAND_RIGHT) && (h.fits[0].flags & FH_FIT_VALID) && (h.fits[0].flags & FH_FIT_RIGHT) && h.fits[0].id == h.v1.hands[0].id);
    check("...its bones as long as they are", std::fabs(h.fits[0].bone_len[5] - 0.025f) < 1e-5 && std::fabs(h.fits[0].pinch_d[0] - 0.08f) < 1e-5);
    check("...and the gestures beside it", !std::memcmp(feed.gestures().magic, FH_GESTURES_MAGIC, 8) && feed.gestures().version >= 2 && (feed.gestures().pinch[1].flags & FH_PINCH_TRACKED) &&
                                              !(feed.gestures().pinch[0].flags & FH_PINCH_TRACKED));

    // through the shared space's own way in: with no tracker publishing a feed, SteamVR's hands are taken
    handsin::HandsIn in("/nonexistent/framespace-test", handsin::From::Auto);
    check("with no feed published, SteamVR's hands are wanted", in.wantsSteamVR());
    int64_t ns = 1000 * kMs;
    auto tick = [&](double gap, bool tracked = true) {
        ns += 11 * kMs;
        feed.Build(tracked ? reading(head, gap) : steamhands::Reading(), uint64_t(ns));
        const handsin::Frame frame{&feed.hands(), sizeof feed.hands(), &feed.gestures()};
        in.Tick(&head, ns, &frame);
    };
    for (int i = 0; i < 30; ++i) tick(0.08);
    check("...and seen: one right hand, from SteamVR", in.hands().size() == 1 && in.hands()[0].right && in.hands()[0].fit && !std::strcmp(in.source(), "steamvr") && !in.fromFeed());
    check("...drawn as seen: another tracker draws them", in.drawn().size() == 1 && in.drawn()[0].right);
    // in the room: 40 cm ahead of the head and 20 cm below it, wherever the head looks
    const float *wrist = in.hands()[0].p[0];
    const double want[3] = {0.5 + head.m[0][2] * -0.4, 1.4, -0.2 + head.m[2][2] * -0.4};
    check("...where it is in the room", near(wrist, want[0], want[1], want[2], 2e-3));
    check("...not pinching", in.pinches().empty() || !in.pinches()[0].down);
    for (int i = 0; i < 10; ++i) tick(0.012);
    bool down = false;
    for (const touch::Pinch &p : in.pinches()) down = down || p.down;
    check("its tips together pinch", down);
    for (int i = 0; i < 10; ++i) tick(0.08);
    down = false;
    for (const touch::Pinch &p : in.pinches()) down = down || p.down;
    check("...and apart again let go", !down);
    for (int i = 0; i < 60; ++i) tick(0.08, false);
    check("a hand SteamVR no longer has is gone", in.hands().empty() && !std::strcmp(in.source(), "none"));

    handsin::HandsIn feedOnly("/nonexistent/framespace-test", handsin::From::Feed);
    feed.Build(reading(head, 0.08), uint64_t(ns));
    const handsin::Frame frame{&feed.hands(), sizeof feed.hands(), &feed.gestures()};
    for (int i = 0; i < 5; ++i) feedOnly.Tick(&head, ns + i * 11 * kMs, &frame);
    check("told to take the feed only, SteamVR's hands are left", feedOnly.hands().empty() && !feedOnly.wantsSteamVR());
    handsin::From from;
    check("the three sources have names", handsin::ParseFrom("auto", from) && handsin::ParseFrom("feed", from) && handsin::ParseFrom("steamvr", from) && from == handsin::From::SteamVR &&
                                             !handsin::ParseFrom("camera", from));
}

int main() {
    joints();
    pinches();
    feed();
    std::printf(failed ? "%d FAILED\n" : "steamhands: all passed\n", failed);
    return failed ? 1 : 0;
}
