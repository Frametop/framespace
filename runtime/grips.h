// Physical controller grips on immersive objects. The binding UI reader
// runs out of process so no socket or JSON work can stall a render.
#pragma once

#include <openvr.h>
#include <cstdint>
#include <map>
#include <string>

namespace steamhands { class Input; }

namespace grips {

class Reader {
public:
    Reader() = default;
    Reader(const Reader &) = delete;
    Reader &operator=(const Reader &) = delete;
    ~Reader() { Stop(); }
    void Stop();
    void Tick(const vr::TrackedDevicePose_t *poses, int64_t now, const steamhands::Input &actions);
    bool Down(uint32_t id) const;

private:
    struct Device {
        std::string serial;
        int64_t seen = 0;
        bool down = false;
    };
    std::map<uint32_t, Device> devices_;
    int pid_ = -1, fd_ = -1;
    int64_t scan_ = 0, retry_ = 0;
    void Start();
    void Close();
};

}  // namespace grips
