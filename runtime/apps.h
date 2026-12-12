// framespace's apps on their sockets (DESIGN.md): it listens on @framespace_app, takes each app's
// packets (and the memfd one may carry) to its world::App, and sends what the app is told. An
// app that breaks the protocol gets an FT_EV_ERROR saying why and is hung up on.
#pragma once

#include "uploads.h"

#include <string>
#include <vector>

namespace apps {

// One connection's next packet: 1 with its type, body and file descriptor (-1: none), 0 when
// none is waiting, -1 when the app hung up or sent something that isn't a packet.
int Read(int fd, uint16_t &type, std::vector<uint8_t> &body, int &passed);

// Everything waiting on `fd` to `app`, and what `app` is to be told back. False when the app is
// to go: it hung up, or broke the protocol (then `why` says how, and it was told).
bool Pump(int fd, world::App &app, std::string &why, world::Upload *upload = nullptr, world::UploadBudget *budget = nullptr);
// What `app` is to be told, sent without waiting: what doesn't fit waits for the next call, in
// order. False when more than kMaxBacklog messages wait: the app isn't reading, and is to go.
constexpr size_t kMaxBacklog = 1 << 14;
bool Flush(int fd, world::App &app);
// Apps connected at once, at the most.
constexpr int kMaxApps = 16;

class Listener {
public:
    explicit Listener(world::World &w) : world_(w) {}
    ~Listener();
    // False with a line on stderr when the socket can't be had.
    bool Open(const std::string &name);
    // New apps in, each app's packets taken, messages out, the gone ones dropped.
    void Tick();
    // Sends the apps what they're to be told, without waiting for the next Tick.
    void Flush();
    // Call after accepting new arrivals. A successful launcher handshake
    // also buys the full grace period for its app to start.
    bool Idle(int64_t nowNs, double seconds) {
        if (count() || !emptySince_) emptySince_ = nowNs;
        return seconds > 0 && double(nowNs - emptySince_) / 1e9 >= seconds;
    }
    bool uploading() const {
        for (const auto &c : conns_) if (c.upload.pending()) return true;
        return false;
    }
    size_t count() const { return conns_.size(); }

private:
    struct Conn {
        int fd;
        uint64_t app;
        world::Upload upload;
    };
    world::World &world_;
    int64_t emptySince_ = 0;
    int listen_ = -1;
    std::vector<Conn> conns_;
};

}  // namespace apps
