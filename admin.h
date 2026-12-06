// ft-space's own commands (commands.h, README.md): a datagram socket, and the scenes they put
// up, model files owned by an app of ft-space's own. Shared by the live space (space.h) and the
// headless one (headless.h).
#pragma once

#include "../avatar/vec.h"
#include "input.h"
#include "volume.h"
#include "world.h"

#include <map>
#include <string>
#include <vector>

namespace admin {

using avatar::Vec;

// The head now, for placing what's new in front of it.
struct Looking {
    Vec between{0, 1.6, 0}, ahead{0, 0, -1};
};

// world::Placer for apps' new scenes (`ctx` is a Looking): in front of the viewer, level, the
// scene's front (+z) toward them. A window near eye height, a volume a little lower.
math34::M PlaceAhead(void *ctx, uint32_t kind, const float size[3]);

class Admin {
public:
    // `in` answers `input`; the rays and fingertips the commands give are Pointers() and Touches().
    Admin(world::World &w, input::Input &in) : world_(w), input_(in), app_(w.Join()) {}
    ~Admin();

    // Its socket. False with a line on stderr.
    bool Open(const std::string &name);
    // Every command waiting, answered. `state` is what `state` answers.
    void Tick(const Looking &l, const std::string &state);
    // The answer to one command line.
    std::string Do(const std::string &line, const Looking &l, const std::string &state);

    // The demo scene (--demo): three shapes at a table's height in front of the head.
    void Demo(const Looking &l);

    // The rays and fingertips given by `point` and `touch`, for input::Input::Tick.
    std::vector<input::Pointer> Pointers() const;
    std::vector<input::Touch> Touches() const;

    bool quit() const { return quit_; }
    size_t count() const { return named_.size(); }

private:
    struct Shown {
        uint32_t scene = 0;
        std::string path;
        volume::Place place;
        double floor = 0;   // `front` stands it with its floor here...
        double turn = 0;    // ...turned this much more than a model file (whose front is -z)
    };

    std::string Add(const std::string &name, const std::string &path, const Looking &l);
    std::string List() const;
    std::string Scenes() const;
    void Forget();   // the volumes whose scene went (their close button)

    world::World &world_;
    input::Input &input_;
    world::App &app_;
    std::map<unsigned, input::Pointer> pointers_;
    std::map<unsigned, input::Touch> touches_;
    std::map<std::string, Shown> named_;
    uint32_t next_ = 1;
    int sock_ = -1;
    bool quit_ = false;
};

}  // namespace admin
