// framespace's apps on their sockets (apps.h).
#include "apps.h"

#include "../lib/sys/ftsock.h"

#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

namespace apps {

int Read(int fd, uint16_t &type, std::vector<uint8_t> &body, int &passed) {
    passed = -1;
    uint8_t buf[FT_MAX_PACKET];
    alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int) * 4)];
    iovec iov{buf, sizeof buf};
    msghdr m{};
    m.msg_iov = &iov, m.msg_iovlen = 1, m.msg_control = ctl, m.msg_controllen = sizeof ctl;
    ssize_t n;
    do n = recvmsg(fd, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    while (n < 0 && errno == EINTR);
    if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK ? 0 : -1;
    // every descriptor that came is taken: one is kept, the rest closed
    for (cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
            for (size_t i = 0; i < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); ++i) {
                int got;
                std::memcpy(&got, CMSG_DATA(c) + i * sizeof(int), sizeof got);
                if (passed < 0) passed = got;
                else close(got);
            }
    ft_head h;
    if (n == 0 || (m.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) || size_t(n) < sizeof h) {
        if (passed >= 0) close(passed), passed = -1;
        return -1;
    }
    std::memcpy(&h, buf, sizeof h);
    if (h.size != size_t(n) - sizeof h) {
        if (passed >= 0) close(passed), passed = -1;
        return -1;
    }
    type = h.type;
    body.assign(buf + sizeof h, buf + n);
    return 1;
}

bool Flush(int fd, world::App &app) {
    auto &out = app.Out();
    while (!out.empty()) {
        const auto &msg = out.front();
        ssize_t n;
        do n = send(fd, msg.data(), msg.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        while (n < 0 && errno == EINTR);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;   // full: the rest waits for the next tick
        out.pop_front();   // sent, or the socket is gone (Read finds out)
    }
    return out.size() <= kMaxBacklog;
}

bool Pump(int fd, world::App &app, std::string &why, world::Upload *upload, world::UploadBudget *budget) {
    // Never process another packet for a client with an incomplete texture.
    // Peers can still send control messages when this tick's upload budget is gone.
    if (upload && !budget) return why = "upload needs a budget", false;
    for (int i = 0; i < (budget ? 256 : 4096); ++i) {
        uint16_t type = FT_TEXTURE;
        if (upload && upload->pending()) {
            pollfd peer{fd, 0, 0};
            if (poll(&peer, 1, 0) > 0 && (peer.revents & (POLLHUP | POLLERR))) return why = "hung up", false;
            if (!budget->available()) break;
            if (upload->Step(*budget)) continue;
            why = "TEXTURE: upload failed";
        } else {
            if (budget && !budget->available()) {
                ft_head head;
                if (recv(fd, &head, sizeof head, MSG_PEEK | MSG_DONTWAIT) == sizeof head &&
                    (head.type == FT_TEXTURE || head.type == FT_MESH)) break;
            }
            std::vector<uint8_t> body;
            int passed = -1;
            const int r = Read(fd, type, body, passed);
            if (r == 0) break;
            if (r < 0) return why = "hung up", false;
            why = app.Take(type, body.data(), body.size(), passed, upload);
            if (budget && why.empty()) {
                if (type == FT_TEXTURE) {
                    ft_texture t;
                    std::memcpy(&t, body.data(), sizeof t);
                    budget->charge(upload && upload->pending() ? 1 : size_t(t.width) * t.height * 4);
                } else if (type == FT_MESH) {
                    ft_mesh m;
                    std::memcpy(&m, body.data(), sizeof m);
                    budget->charge(size_t(m.vertices) * 32 + m.indices * 4 + m.parts * sizeof(ft_part));
                }
            }
        }
        if (!why.empty()) {
            ft_ev_error e{};
            e.code = type;
            std::snprintf(e.text, sizeof e.text, "%s", why.c_str());
            Flush(fd, app);
            std::vector<uint8_t> msg(sizeof(ft_head) + sizeof e);
            ft_head h{FT_EV_ERROR, 0, sizeof e};
            std::memcpy(msg.data(), &h, sizeof h), std::memcpy(msg.data() + sizeof h, &e, sizeof e);
            send(fd, msg.data(), msg.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
            return false;
        }
    }
    if (!Flush(fd, app)) return why = "it isn't reading what it's sent", false;
    return true;
}

Listener::~Listener() {
    for (Conn &c : conns_) {
        if (world::App *a = world_.Find(c.app)) world_.Leave(*a);
        close(c.fd);
    }
    if (listen_ >= 0) close(listen_);
}

bool Listener::Open(const std::string &name) {
    listen_ = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un addr;
    const socklen_t len = ft_sock_addr(name.c_str(), &addr);
    if (listen_ < 0 || !len || bind(listen_, reinterpret_cast<sockaddr *>(&addr), len) != 0 || listen(listen_, 16) != 0)
        return std::fprintf(stderr, "space: can't listen on @%s (already running?)\n", name.c_str()), false;
    return true;
}

void Listener::Tick() {
    for (;;) {
        const int fd = accept4(listen_, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (fd < 0) break;
        // only this user's programs: the socket is abstract, so anyone on the machine could connect
        ucred cred{};
        socklen_t cl = sizeof cred;
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &cl) != 0 || cred.uid != getuid()) {
            close(fd);
            continue;
        }
        if (conns_.size() >= kMaxApps) {   // each may hold FT_MAX_BYTES: so many and no more
            std::fprintf(stderr, "space: %d apps already, no more\n", kMaxApps);
            close(fd);
            continue;
        }
        int buf = 1 << 20;
        setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buf, sizeof buf);
        conns_.push_back({fd, world_.Join().id(), {}});
    }
    // Give each peer first use of the common byte and time allowance in turn.
    if (conns_.size() > 1) std::rotate(conns_.begin(), conns_.begin() + 1, conns_.end());
    world::UploadBudget budget;
    for (size_t i = 0; i < conns_.size();) {
        world::App *a = world_.Find(conns_[i].app);
        std::string why;
        if (a && Pump(conns_[i].fd, *a, why, &conns_[i].upload, &budget)) {
            ++i;
            continue;
        }
        if (a) {
            if (why != "hung up") std::fprintf(stderr, "space: %s (%s): %s\n", a->name().c_str(), a->greeted() ? "app" : "not yet greeted", why.c_str());
            world_.Leave(*a);
        }
        close(conns_[i].fd);
        conns_.erase(conns_.begin() + long(i));
    }
}

void Listener::Flush() {
    for (const Conn &c : conns_)
        if (world::App *a = world_.Find(c.app)) apps::Flush(c.fd, *a);
}

}  // namespace apps
