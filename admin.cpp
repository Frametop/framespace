// ft-space's own commands (admin.h).
#include "admin.h"

#include "../conf/ftsock.h"
#include "commands.h"
#include "modelscene.h"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstddef>
#include <cstdio>

namespace admin {

namespace {

math34::M Pose(const volume::Place &p) { return math34::YawAt(p.yaw, p.scale, p.at.x, p.at.y, p.at.z); }

}  // namespace

math34::M PlaceAhead(void *ctx, uint32_t kind, const float size[3]) {
    const Looking &l = *static_cast<const Looking *>(ctx);
    Vec level{l.ahead.x, 0, l.ahead.z};
    level = level.norm() > 1e-3 ? level.unit() : Vec{0, 0, -1};
    const double away = kind == FT_WINDOW ? 1.1 : 1.0 + size[2] / 2;
    const Vec at = Vec{l.between.x, l.between.y - (kind == FT_WINDOW ? 0.1 : 0.25), l.between.z} + level * away;
    const double yaw = volume::Facing(at, l.between) + volume::kPi;
    return math34::YawAt(yaw, 1, at.x, at.y, at.z);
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
    return true;
}

void Admin::Tick(const Looking &l, const std::string &state) {
    char buf[1100];
    sockaddr_un from{};
    socklen_t fromLen = sizeof from;
    ssize_t n;
    while (sock_ >= 0 && (n = recvfrom(sock_, buf, sizeof buf - 1, 0, reinterpret_cast<sockaddr *>(&from), &fromLen)) > 0) {
        buf[n] = 0;
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) buf[--n] = 0;
        const std::string reply = Do(buf, l, state);
        if (fromLen > offsetof(sockaddr_un, sun_path)) sendto(sock_, reply.data(), reply.size(), 0, reinterpret_cast<sockaddr *>(&from), fromLen);
        fromLen = sizeof from;
    }
}

std::string Admin::Do(const std::string &line, const Looking &l, const std::string &state) {
    const spacecmd::Command c = spacecmd::Parse(line);
    switch (c.kind) {
        case spacecmd::Command::kBad: return "error " + c.why + " (" + spacecmd::kUsage + ")";
        case spacecmd::Command::kQuit: return quit_ = true, "ok";
        case spacecmd::Command::kState: return "ok " + state;
        case spacecmd::Command::kList: return List();
        case spacecmd::Command::kAdd: return Add(c.name, c.path, l);
        default: break;
    }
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
