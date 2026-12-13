// framespace's own commands (admin.h).
#include "admin.h"

#include "../lib/sys/ftsock.h"
#include "commands.h"
#include "modelscene.h"
#include "place.h"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace admin {

namespace {

math34::M Pose(const volume::Place &p) { return math34::YawAt(p.yaw, p.scale, p.at.x, p.at.y, p.at.z); }

}  // namespace

math34::M PlaceAhead(void *ctx, uint32_t kind, const float size[3], const std::vector<world::Placed> &taken) {
    const Looking &l = *static_cast<const Looking *>(ctx);
    return place::Ahead(l.between, l.ahead, kind, size, taken);
}

Admin::~Admin() {
    if (sock_ >= 0) close(sock_);
}

bool Admin::Open(const std::string &name) {
    sock_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un addr;
    const socklen_t len = ft_sock_addr(name.c_str(), &addr);
    if (sock_ < 0 || !len || bind(sock_, reinterpret_cast<sockaddr *>(&addr), len) != 0)
        return std::fprintf(stderr, "space: can't bind @%s (already running?)\n", name.c_str()), false;
    // each command comes with who sent it: the socket is abstract, so anyone on the machine could
    const int on = 1;
    if (setsockopt(sock_, SOL_SOCKET, SO_PASSCRED, &on, sizeof on) != 0)
        return std::fprintf(stderr, "space: @%s: can't learn who sends commands\n", name.c_str()), false;
    return true;
}

void Admin::Tick(const Looking &l, const std::string &state) {
    char buf[1100];
    sockaddr_un from{};
    socklen_t fromLen = sizeof from;
    alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(ucred))];
    ssize_t n;
    for (;;) {
        iovec iov{buf, sizeof buf - 1};
        msghdr m{};
        m.msg_name = &from, m.msg_namelen = sizeof from, m.msg_iov = &iov, m.msg_iovlen = 1, m.msg_control = ctl, m.msg_controllen = sizeof ctl;
        if (sock_ < 0 || (n = recvmsg(sock_, &m, 0)) <= 0) break;
        fromLen = m.msg_namelen;
        // only this user's programs
        bool mine = false;
        for (cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_CREDENTIALS && c->cmsg_len >= CMSG_LEN(sizeof(ucred))) {
                ucred cred;
                std::memcpy(&cred, CMSG_DATA(c), sizeof cred);
                mine = cred.uid == getuid();
            }
        if (!mine) continue;
        buf[n] = 0;
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) buf[--n] = 0;
        const std::string reply = Do(buf, l, state);
        if (fromLen > offsetof(sockaddr_un, sun_path)) sendto(sock_, reply.data(), reply.size(), 0, reinterpret_cast<sockaddr *>(&from), fromLen);
    }
}

std::string Admin::Do(const std::string &line, const Looking &l, const std::string &state) {
    const spacecmd::Command c = spacecmd::Parse(line);
    switch (c.kind) {
        case spacecmd::Command::kBad: return "error " + c.why + " (" + spacecmd::kUsage + ")";
        case spacecmd::Command::kQuit: return quit_ = true, "ok";
        case spacecmd::Command::kState: return "ok " + state;
        case spacecmd::Command::kList: return Forget(), List();
        case spacecmd::Command::kScenes: return Scenes();
        case spacecmd::Command::kInput: return "ok\n" + input_.Describe();
        case spacecmd::Command::kPoint: {
            if (c.off) return pointers_.erase(c.id), "ok";
            input::Pointer &p = pointers_[c.id];
            p.id = 1000000 + c.id, p.source = FT_SRC_CONTROLLER, p.pressed = c.down;   // apart from the live space's own rays
            const double o[3] = {c.at.x, c.at.y, c.at.z}, d[3] = {c.dir.x, c.dir.y, c.dir.z};
            for (int k = 0; k < 3; ++k) p.origin[k] = float(o[k]), p.dir[k] = float(d[k]);
            // A simulated controller points down its local -Z. The point
            // command specifies no roll, so keep its right axis level.
            const avatar::Vec back = avatar::Vec{-d[0],-d[1],-d[2]}.unit();
            const avatar::Vec right = std::abs(back.y) > .99999 ? avatar::Vec{1,0,0} : avatar::Vec{0,1,0}.cross(back).unit();
            const avatar::Vec up = back.cross(right);
            p.posed = true;
            p.device = {{float(right.x),float(up.x),float(back.x),p.origin[0],
                         float(right.y),float(up.y),float(back.y),p.origin[1],
                         float(right.z),float(up.z),float(back.z),p.origin[2]}};
            return "ok";
        }
        case spacecmd::Command::kTouch: {
            if (c.off) return touches_.erase(c.id), "ok";
            input::Touch &t = touches_[c.id];
            t.id = 1000000 + c.id, t.tip[0] = float(c.at.x), t.tip[1] = float(c.at.y), t.tip[2] = float(c.at.z);
            return "ok";
        }
        case spacecmd::Command::kAdd: return Add(c.name, c.path, l);
        default: break;
    }
    Forget();
    auto it = named_.find(c.name);
    if (it == named_.end()) return "error no volume called " + c.name;
    Shown &v = it->second;
    if (c.kind == spacecmd::Command::kRemove) {
        world_.Close(app_.id(), v.scene);
        named_.erase(it);
        return "ok";
    }
    volume::Place p = v.place;
    if (c.kind == spacecmd::Command::kFront) {
        p = volume::Ahead(l.between, l.ahead, v.floor, v.place.scale);
        p.yaw += v.turn;
    } else {
        p.at = c.at;
        if (c.hasYaw) p.yaw = c.yaw;
        if (c.hasScale) p.scale = c.scale;
        if (!volume::Valid(p))
            return "error move: out of reach (" + std::to_string(int(volume::kReach)) + " m each way) or a scale outside 0.05 to " +
                   std::to_string(int(volume::kLargest));
    }
    v.place = p;
    world_.Move(app_.id(), v.scene, Pose(p));
    return "ok";
}

// Made in an app's scene space, so its front is +z, not a model file's -z.
void Admin::Demo(const Looking &l) {
    std::string why;
    Shown v;
    v.scene = next_++, v.path = "(demo)";
    v.floor = l.between.y - 0.45, v.turn = volume::kPi;
    v.place = volume::Ahead(l.between, l.ahead, v.floor);
    v.place.yaw += v.turn;
    const modelscene::Scene s = modelscene::Demo();
    if (!world_.Make(app_, v.scene, "Demo", s.mesh, s.mats, s.textures, why)) {
        std::fprintf(stderr, "space: the demo: %s\n", why.c_str());
        return;
    }
    world_.Move(app_.id(), v.scene, Pose(v.place));
    named_["demo"] = v;
}

std::string Admin::Add(const std::string &name, const std::string &path, const Looking &l) {
    if (named_.count(name)) return "error there is a volume called " + name + " already (remove it first)";
    if (int(named_.size()) >= volume::kMax) return "error " + std::to_string(volume::kMax) + " volumes at once at the most";
    bodyfile::Body body;
    std::string model, err;
    if (!volume::Load(path, body, model, err)) return "error " + err;
    const modelscene::Scene s = modelscene::FromBody(body);
    Shown v;
    v.scene = next_++, v.path = path;
    v.place = volume::Ahead(l.between, l.ahead, 0);
    if (!world_.Make(app_, v.scene, model.empty() ? "Volume" : model, s.mesh, s.mats, s.textures, err)) return "error " + err;
    world_.Move(app_.id(), v.scene, Pose(v.place));
    named_[name] = v;
    return "ok";
}

std::vector<input::Pointer> Admin::Pointers() const {
    std::vector<input::Pointer> out;
    for (const auto &p : pointers_) out.push_back(p.second);
    return out;
}

std::vector<input::Touch> Admin::Touches() const {
    std::vector<input::Touch> out;
    for (const auto &t : touches_) out.push_back(t.second);
    return out;
}

void Admin::Forget() {
    const std::vector<world::Placed> scenes = world_.Scenes();
    for (auto it = named_.begin(); it != named_.end();) {
        const bool there = std::any_of(scenes.begin(), scenes.end(), [&](const world::Placed &p) { return p.app == app_.id() && p.scene == it->second.scene; });
        it = there ? std::next(it) : named_.erase(it);
    }
}

// Every scene, a line each: app, scene, kind, where its own space's origin is in the room, which
// way its front faces (degrees from +z, about +y), its box, and its title.
std::string Admin::Scenes() const {
    const std::vector<world::Placed> scenes = world_.Scenes();
    std::string out = "ok " + std::to_string(scenes.size());
    for (const world::Placed &p : scenes) {
        char line[300];
        const double yaw = std::atan2(double(p.pose.m[2]), double(p.pose.m[10])) * 180 / volume::kPi;
        std::snprintf(line, sizeof line, "\n%llu %u %s %.3f %.3f %.3f %.1f %.3f %.3f %.3f %.3f %.3f %.3f ", static_cast<unsigned long long>(p.app), p.scene,
                      p.kind == FT_WINDOW ? "window" : p.kind == FT_VOLUME ? "volume" : "immersive", p.pose.m[3], p.pose.m[7], p.pose.m[11], yaw, p.lo[0], p.lo[1], p.lo[2], p.hi[0], p.hi[1],
                      p.hi[2]);
        out += line + p.title;
    }
    return out;
}

std::string Admin::List() const {
    std::string out = "ok " + std::to_string(named_.size());
    for (const auto &n : named_) {
        char line[200];
        const volume::Place &p = n.second.place;
        std::snprintf(line, sizeof line, "\n%s %.3f %.3f %.3f %.1f %.3f ", n.first.c_str(), p.at.x, p.at.y, p.at.z, p.yaw * 180 / volume::kPi, p.scale);
        out += line + n.second.path;
    }
    return out;
}

}  // namespace admin
