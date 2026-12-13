// A press held in the shared space (hold.h).
#include "hold.h"

#include <cmath>
#include <cstring>

namespace hold {

using math34::M;

namespace {

float Length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

}  // namespace

glow::Thing ThingOf(const pick::Hit &hit) {
    glow::Thing t;
    if (!hit.button()) return t;
    t.app = hit.app, t.scene = hit.scene, t.lights = hit.lights, t.part = uint32_t(hit.part);
    return t;
}

Hold Teller::Press(const pick::Hit &hit, uint32_t source, float slack, const M *device) {
    Hold h;
    if (!hit.input) return h;   // nothing, or something that only blocks: the press goes nowhere
    h.app = hit.app, h.scene = hit.scene, h.entity = hit.entity, h.source = source, h.dist = hit.t, h.thing = ThingOf(hit);
    std::memcpy(h.off, hit.off, sizeof h.off);
    h.slack = slack;
    h.entityWorld = hit.world;
    std::memcpy(h.start, hit.point, sizeof h.start), std::memcpy(h.last, hit.point, sizeof h.last);
    for (const world::Placed &p : world_.Scenes()) {
        if (p.app != hit.app || p.scene != hit.scene) continue;
        math34::Inverse(p.pose, h.sceneInverse);
        h.scale = std::hypot(p.pose.m[0], p.pose.m[4], p.pose.m[8]);
    }
    math34::Apply(h.sceneInverse, hit.point, h.sceneHit);
    h.kind = hit.part == chrome::Part::Bar ? Kind::Move : hit.part == chrome::Part::Close ? Kind::Close : Kind::Target;
    if (device && h.kind == Kind::Target && world_.DragPoses(h.app, h.scene)) {
        h.posed = true;
        h.firstDevice = h.device = *device;
    }
    h.gesture = ++gestures_;
    if (h.kind == Kind::Target) Send(h, FT_PRESS, h.start);
    return h;
}

void Teller::Send(const Hold &h, uint32_t kind, const float now[3]) {
    ft_ev_event ev{};
    ev.scene = h.scene, ev.entity = h.entity, ev.kind = kind, ev.source = h.source, ev.gesture = h.gesture;
    M toEntity;
    math34::Inverse(h.entityWorld, toEntity);
    math34::Apply(toEntity, now, ev.local);
    math34::Apply(h.sceneInverse, now, ev.point);
    const float moved[3] = {now[0] - h.start[0], now[1] - h.start[1], now[2] - h.start[2]};
    math34::ApplyDir(h.sceneInverse, moved, ev.translation);
    if (h.posed) {
        const auto pose = math34::Mul(h.sceneInverse, kind == FT_DRAG_BEGIN ? h.firstDevice : h.device);
        std::memcpy(ev.device, pose.m, sizeof ev.device);
    }
    world_.Event(h.app, ev);
}

void Teller::Follow(Hold &h, const float now[3], const float toward[3]) {
    std::memcpy(h.last, now, sizeof h.last);
    if (h.kind == Kind::Target) {
        const float moved[3] = {now[0] - h.start[0], now[1] - h.start[1], now[2] - h.start[2]};
        // a drag begins where it was pressed, however far that is by the time it's a drag
        // A wrist can roll about a stationary laser.
        bool turned = false;
        if (h.posed && !h.dragging)
            for (int i = 0; i < 12; ++i)
                if (i % 4 != 3 && std::abs(h.device.m[i] - h.firstDevice.m[i]) > .04f) turned = true;
        if (!h.dragging && (turned || Length(moved) > h.slack)) h.dragging = true, Send(h, FT_DRAG_BEGIN, h.start);
        if (h.dragging) Send(h, FT_DRAG_CHANGE, now);
    } else if (h.kind == Kind::Move) {
        const double yaw = std::atan2(double(toward[0]) - now[0], double(toward[2]) - now[2]);
        M pose = math34::YawAt(yaw, h.scale, 0, 0, 0);
        float turned[3];
        math34::ApplyDir(pose, h.sceneHit, turned);
        for (int k = 0; k < 3; ++k) pose.m[k * 4 + 3] = now[k] - turned[k];
        world_.Move(h.app, h.scene, pose);
    }
}

void Teller::Release(Hold &h, bool overClose) {
    if (h.kind == Kind::Target) {
        Send(h, FT_RELEASE, h.last);
        if (h.dragging) Send(h, FT_DRAG_END, h.last);
        else Send(h, FT_TAP, h.start);
    } else if (h.kind == Kind::Close && overClose) {
        world_.Close(h.app, h.scene);
    }
}

void Teller::Drop(Hold &h) {
    if (h.kind != Kind::Target) return;
    Send(h, FT_RELEASE, h.last);
    if (h.dragging) Send(h, FT_DRAG_END, h.last);
}

}  // namespace hold
