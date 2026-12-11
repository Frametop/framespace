// A world of rigid bodies on Jolt Physics (ftspace_physics.h): the bodies, the step, and who
// touches whom.
//
// Jolt tells of contacts only between bodies that are awake, and calls one ended when they fall
// asleep. Here two bodies touch until they part: the pairs are kept between steps, and one that
// wasn't seen this step has ended unless both are asleep.
#include "ftspace_physics.h"
#include "shapes.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

using namespace JPH;

namespace {

constexpr uint kMaxBodies = 4096, kMaxPairs = 16384, kMaxContacts = 8192;
constexpr float kStep = 1 / 60.0f;   // about a step's time
constexpr ObjectLayer kStill = 0, kMoving = 1;

class Layers final : public BroadPhaseLayerInterface {
public:
    uint GetNumBroadPhaseLayers() const override { return 2; }
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer l) const override { return BroadPhaseLayer(BroadPhaseLayer::Type(l)); }
};

// Things that stay don't meet each other.
class BroadFilter final : public ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(ObjectLayer a, BroadPhaseLayer b) const override { return a == kMoving || b == BroadPhaseLayer(kMoving); }
};
class PairFilter final : public ObjectLayerPairFilter {
public:
    bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override { return a == kMoving || b == kMoving; }
};

// A body's collision group holds its group's bits, and its subgroup its mask.
class Groups final : public GroupFilter {
public:
    bool CanCollide(const CollisionGroup &a, const CollisionGroup &b) const override {
        return (a.GetGroupID() & b.GetSubGroupID()) && (b.GetGroupID() & a.GetSubGroupID());
    }
};

class InMask final : public BodyFilter {
public:
    explicit InMask(uint32_t mask) : mask(mask) {}
    bool ShouldCollideLocked(const Body &b) const override { return b.GetCollisionGroup().GetGroupID() & mask; }

private:
    uint32_t mask;
};

struct Pair {
    uint64_t a, b;   // a < b
    bool operator<(const Pair &o) const { return a != o.a ? a < o.a : b < o.b; }
};

struct Touch {
    float pos[3] = {};
    float impulse = 0;
    bool seen = false, told = false;
};

Vec3 Velocity(const Body &b) { return b.IsStatic() ? Vec3::sZero() : b.GetLinearVelocity(); }

class Touches final : public ContactListener {
public:
    std::map<Pair, Touch> all;

    void OnContactAdded(const Body &a, const Body &b, const ContactManifold &m, ContactSettings &s) override { See(a, b, m, s); }
    void OnContactPersisted(const Body &a, const Body &b, const ContactManifold &m, ContactSettings &s) override { See(a, b, m, s); }

private:
    void See(const Body &a, const Body &b, const ContactManifold &m, const ContactSettings &s) {
        bool sensed = s.mIsSensor || a.IsSensor() || b.IsSensor();
        // Jolt asks for contacts a little ahead of touching: it's one when they get there this step
        float gap = -m.mPenetrationDepth;
        if (gap > (sensed ? 0 : 0.001f)) {
            float closing = (Velocity(a) - Velocity(b)).Dot(m.mWorldSpaceNormal);
            if (sensed || closing * kStep < gap) return;
        }
        float impulse = 0;
        if (!sensed && (a.IsDynamic() || b.IsDynamic())) {
            CollisionEstimationResult r;
            EstimateCollisionResponse(a, b, m, r, s, 0.25f, 4);
            for (float i : r.mContactImpulse) impulse += i;
        }
        uint64_t x = a.GetUserData(), y = b.GetUserData();
        Touch &t = all[x < y ? Pair{x, y} : Pair{y, x}];
        if (!t.seen) t.impulse = 0;
        t.impulse += impulse;
        RVec3 p = RVec3::sZero();
        uint n = uint(m.mRelativeContactPointsOn1.size());
        for (uint i = 0; i < n; i++) p += m.GetWorldSpaceContactPointOn1(i);
        if (n) p /= Real(n);
        Vec3(p).StoreFloat3(reinterpret_cast<Float3 *>(t.pos));
        t.seen = true;
    }
};

void Start() {
    static std::once_flag once;
    std::call_once(once, [] {
        RegisterDefaultAllocator();
        Factory::sInstance = new Factory();
        RegisterTypes();
    });
}

Vec3 V(const float v[3]) { return Vec3(v[0], v[1], v[2]); }
Quat Q(const float q[4]) {
    Quat r(q[0], q[1], q[2], q[3]);
    return r.LengthSq() > 1e-6f && !r.IsNaN() ? r.Normalized() : Quat::sIdentity();
}
void Out(Vec3Arg v, float o[3]) {
    for (int i = 0; i < 3; i++) o[i] = v[i];
}
void Out(QuatArg q, float o[4]) {
    for (int i = 0; i < 4; i++) o[i] = q.GetXYZW()[i];
}
EMotionType Motion(uint32_t m) { return m == FTP_DYNAMIC ? EMotionType::Dynamic : m == FTP_KINEMATIC ? EMotionType::Kinematic : EMotionType::Static; }

}  // namespace

struct ftp_world {
    Layers layers;
    BroadFilter broad;
    PairFilter pairs;
    Ref<Groups> groups = new Groups;
    Touches touches;
    TempAllocatorMalloc temp;
    JobSystemSingleThreaded jobs{cMaxPhysicsJobs};
    PhysicsSystem system;
    struct Held {
        BodyID body;
        bool nothing;   // it has no shape to meet anything with
    };
    std::unordered_map<uint64_t, Held> bodies;
    std::vector<ftp_moved> moved;
    std::vector<ftp_contact> contacts;

    BodyInterface &Bodies() { return system.GetBodyInterfaceNoLock(); }
    const BodyID *Find(uint64_t id) const {
        auto it = bodies.find(id);
        return it == bodies.end() ? nullptr : &it->second.body;
    }
    bool Awake(uint64_t id) {
        const BodyID *b = Find(id);
        return !b || Bodies().IsActive(*b);
    }
};

ftp_world *ftp_world_new(const float gravity[3]) {
    Start();
    auto *w = new ftp_world;
    w->system.Init(kMaxBodies, 0, kMaxPairs, kMaxContacts, w->layers, w->broad, w->pairs);
    // for things centimetres across, where Jolt's own are for metres
    PhysicsSettings s = w->system.GetPhysicsSettings();
    s.mSpeculativeContactDistance = 0.005f;
    s.mPenetrationSlop = 0.001f;
    s.mMinVelocityForRestitution = 0.25f;
    s.mPointVelocitySleepThreshold = 0.01f;
    s.mContactPointPreserveLambdaMaxDistSq = 0.003f * 0.003f;
    w->system.SetPhysicsSettings(s);
    w->system.SetContactListener(&w->touches);
    w->system.SetGravity(V(gravity));
    return w;
}

void ftp_world_free(ftp_world *w) {
    if (!w) return;
    for (auto &b : w->bodies) {
        w->Bodies().RemoveBody(b.second.body);
        w->Bodies().DestroyBody(b.second.body);
    }
    delete w;
}

void ftp_gravity(ftp_world *w, const float gravity[3]) { w->system.SetGravity(V(gravity)); }

void ftp_add(ftp_world *w, const struct ftp_body *b) {
    BodyInterface &bodies = w->Bodies();
    Vec3 linear = Vec3::sZero(), angular = Vec3::sZero();
    if (const BodyID *old = w->Find(b->id)) {
        bodies.GetLinearAndAngularVelocity(*old, linear, angular);
        bodies.RemoveBody(*old);
        bodies.DestroyBody(*old);
        w->bodies.erase(b->id);
    }
    uint32_t motion = b->motion;
    EAllowedDOFs free = EAllowedDOFs(0x3f & ~b->locks);
    if (motion == FTP_DYNAMIC && free == EAllowedDOFs::None) motion = FTP_KINEMATIC;
    bool nothing;
    ShapeRefC shape = FtpShape(b->shapes, b->shape_count, motion == FTP_DYNAMIC, nothing);
    BodyCreationSettings s(shape, RVec3(V(b->pos)), Q(b->rot), Motion(motion), motion == FTP_STATIC ? kStill : kMoving);
    s.mUserData = b->id;
    s.mIsSensor = b->sensor;
    s.mCollideKinematicVsNonDynamic = motion != FTP_STATIC;
    s.mCollisionGroup = CollisionGroup(w->groups, nothing ? 0 : b->group, nothing ? 0 : b->mask);
    s.mAllowedDOFs = free == EAllowedDOFs::None ? EAllowedDOFs::All : free;
    s.mAllowDynamicOrKinematic = !shape->MustBeStatic();
    s.mFriction = std::max(b->friction, 0.0f);
    s.mRestitution = std::clamp(b->restitution, 0.0f, 1.0f);
    s.mLinearDamping = std::max(b->linear_damping, 0.0f);
    s.mAngularDamping = std::max(b->angular_damping, 0.0f);
    s.mGravityFactor = b->gravity;
    s.mMotionQuality = b->continuous ? EMotionQuality::LinearCast : EMotionQuality::Discrete;
    if (shape->MustBeStatic()) {
        s.mOverrideMassProperties = EOverrideMassProperties::MassAndInertiaProvided;
        s.mMassPropertiesOverride.mMass = 1;
        s.mMassPropertiesOverride.mInertia = Mat44::sIdentity();
    } else {
        s.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
        s.mMassPropertiesOverride.mMass = std::max(b->mass, 1e-4f);
    }
    if (motion != FTP_STATIC) {
        s.mLinearVelocity = linear;
        s.mAngularVelocity = angular;
    }
    BodyID id = bodies.CreateAndAddBody(s, motion == FTP_STATIC ? EActivation::DontActivate : EActivation::Activate);
    if (id.IsInvalid()) return;   // (4096 already)
    w->bodies[b->id] = {id, nothing};
}

// What rested on something that has gone, or moved, has to notice.
static void WakeRound(ftp_world *w, const BodyID &id) {
    TransformedShape s = w->Bodies().GetTransformedShape(id);
    AABox box = s.GetWorldSpaceBounds();
    box.ExpandBy(Vec3::sReplicate(0.01f));
    w->Bodies().ActivateBodiesInAABox(box, {}, {});
}

void ftp_remove(ftp_world *w, uint64_t id) {
    const BodyID *b = w->Find(id);
    if (!b) return;
    WakeRound(w, *b);
    w->Bodies().RemoveBody(*b);
    w->Bodies().DestroyBody(*b);
    w->bodies.erase(id);
}

void ftp_set_motion(ftp_world *w, uint64_t id, uint32_t motion) {
    const BodyID *b = w->Find(id);
    if (!b) return;
    // (one that can only stay was made without a mass to move by)
    if (motion != FTP_STATIC && w->Bodies().GetShape(*b)->MustBeStatic()) return;
    w->Bodies().SetMotionType(*b, Motion(motion), motion == FTP_STATIC ? EActivation::DontActivate : EActivation::Activate);
    w->Bodies().SetObjectLayer(*b, motion == FTP_STATIC ? kStill : kMoving);
}

void ftp_place(ftp_world *w, uint64_t id, const float pos[3], const float rot[4]) {
    const BodyID *b = w->Find(id);
    if (!b) return;
    WakeRound(w, *b);
    w->Bodies().SetPositionAndRotation(*b, RVec3(V(pos)), Q(rot),
                                       w->Bodies().GetMotionType(*b) == EMotionType::Static ? EActivation::DontActivate : EActivation::Activate);
    WakeRound(w, *b);
}

void ftp_carry(ftp_world *w, uint64_t id, const float pos[3], const float rot[4], float dt) {
    const BodyID *b = w->Find(id);
    if (b && dt > 0 && w->Bodies().GetMotionType(*b) == EMotionType::Kinematic) w->Bodies().MoveKinematic(*b, RVec3(V(pos)), Q(rot), dt);
}

void ftp_set_velocity(ftp_world *w, uint64_t id, const float linear[3], const float angular[3]) {
    const BodyID *b = w->Find(id);
    if (!b || w->Bodies().GetMotionType(*b) == EMotionType::Static) return;
    w->Bodies().SetLinearAndAngularVelocity(*b, V(linear), V(angular));
}

void ftp_push(ftp_world *w, uint64_t id, uint32_t kind, const float v[3], const float *at) {
    const BodyID *b = w->Find(id);
    if (!b || w->Bodies().GetMotionType(*b) != EMotionType::Dynamic) return;
    BodyInterface &bodies = w->Bodies();
    switch (kind) {
    case FTP_FORCE: at ? bodies.AddForce(*b, V(v), RVec3(V(at))) : bodies.AddForce(*b, V(v)); break;
    case FTP_TORQUE: bodies.AddTorque(*b, V(v)); break;
    case FTP_IMPULSE: at ? bodies.AddImpulse(*b, V(v), RVec3(V(at))) : bodies.AddImpulse(*b, V(v)); break;
    case FTP_TURN_IMPULSE: bodies.AddAngularImpulse(*b, V(v)); break;
    }
}

void ftp_step(ftp_world *w, float dt) {
    if (!(dt > 0)) return;
    for (auto &t : w->touches.all) t.second.seen = false;
    // (those that fall asleep in this step moved in it too)
    BodyIDVector awake;
    w->system.GetActiveBodies(EBodyType::RigidBody, awake);
    w->system.Update(dt, dt > 1.0f / 50 ? 2 : 1, &w->temp, &w->jobs);

    w->moved.clear();
    for (const BodyID &id : awake) {
        ftp_moved m;
        RVec3 p;
        Quat q;
        Vec3 linear, angular;
        w->Bodies().GetPositionAndRotation(id, p, q);
        w->Bodies().GetLinearAndAngularVelocity(id, linear, angular);
        m.id = w->Bodies().GetUserData(id);
        Out(Vec3(p), m.pos);
        Out(q, m.rot);
        Out(linear, m.linear);
        Out(angular, m.angular);
        w->moved.push_back(m);
    }

    w->contacts.clear();
    for (auto it = w->touches.all.begin(); it != w->touches.all.end();) {
        auto &[pair, t] = *it;
        ftp_contact c = {pair.a, pair.b, FTP_ENDED, {t.pos[0], t.pos[1], t.pos[2]}, t.impulse};
        bool both = w->Find(pair.a) && w->Find(pair.b);
        if (both && !t.seen && !w->Awake(pair.a) && !w->Awake(pair.b)) {
            ++it;
            continue;
        }
        if (both && t.seen) {
            c.phase = t.told ? FTP_UPDATED : FTP_BEGAN;
            t.told = true;
            ++it;
        } else {
            it = w->touches.all.erase(it);
        }
        w->contacts.push_back(c);
    }
}

uint32_t ftp_moves(const ftp_world *w, struct ftp_moved *out, uint32_t cap) {
    std::copy_n(w->moved.begin(), std::min<size_t>(cap, w->moved.size()), out);
    return uint32_t(w->moved.size());
}

uint32_t ftp_contacts(const ftp_world *w, struct ftp_contact *out, uint32_t cap) {
    std::copy_n(w->contacts.begin(), std::min<size_t>(cap, w->contacts.size()), out);
    return uint32_t(w->contacts.size());
}

uint32_t ftp_ray(const ftp_world *w, const float from[3], const float to[3], uint32_t mask, struct ftp_hit *out, uint32_t cap) {
    Vec3 way = V(to) - V(from);
    if (way.LengthSq() < 1e-12f) return 0;
    RRayCast ray(RVec3(V(from)), way);
    ClosestHitPerBodyCollisionCollector<CastRayCollector> hits;
    w->system.GetNarrowPhaseQueryNoLock().CastRay(ray, RayCastSettings(), hits, {}, {}, InMask(mask));
    hits.Sort();
    uint32_t n = 0;
    for (const RayCastResult &r : hits.mHits) {
        if (n < cap) {
            BodyLockRead lock(w->system.GetBodyLockInterfaceNoLock(), r.mBodyID);
            const Body &b = lock.GetBody();
            RVec3 p = ray.GetPointOnRay(r.mFraction);
            out[n].id = b.GetUserData();
            out[n].at = r.mFraction;
            Out(Vec3(p), out[n].pos);
            Out(b.GetWorldSpaceSurfaceNormal(r.mSubShapeID2, p), out[n].normal);
        }
        n++;
    }
    return std::min(n, cap);
}
