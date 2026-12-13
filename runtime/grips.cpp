#include "grips.h"
#include "../hands/steamvr/input.h"
#include "../lib/steamvr/vrdevices.h"

#include <cstdio>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace grips {

void Reader::Start() {
    char exe[4096];
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe);
    if (n <= 0 || size_t(n) == sizeof exe) return;
    std::string path(exe, size_t(n));
    path = path.substr(0, path.rfind('/')) + "/grips.py";
    if (access(path.c_str(), R_OK)) return;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) return;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, pair[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclosefrom_np(&actions, 3);
    char python[] = "/usr/bin/python3", isolated[] = "-I", noCache[] = "-B";
    char *argv[] = {python, isolated, noCache, path.data(), nullptr};
    pid_t child;
    const int error = posix_spawn(&child, python, &actions, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(pair[1]);
    if (error) { close(pair[0]); return; }
    pid_ = child;
    fd_ = pair[0];
}

void Reader::Close() {
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    if (pid_ > 0) {
        kill(pid_, SIGTERM);
        while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
        pid_ = -1;
    }
}

void Reader::Stop() {
    Close();
    devices_.clear();
    scan_ = retry_ = 0;
}

bool Reader::Down(uint32_t id) const {
    auto it = devices_.find(id);
    return it != devices_.end() && it->second.down;
}

void Reader::Tick(const vr::TrackedDevicePose_t *poses, int64_t now, const steamhands::Input &actions) {
    if (now >= scan_) {
        scan_ = now + 500'000'000;
        for (uint32_t i = 0; i < vr::k_unMaxTrackedDeviceCount; ++i) {
            auto *system = vr::VRSystem();
            if (!poses[i].bDeviceIsConnected || system->GetTrackedDeviceClass(i) != vr::TrackedDeviceClass_Controller) {
                devices_.erase(i);
                continue;
            }
            char type[128]{}, model[128]{}, serial[256]{};
            system->GetStringTrackedDeviceProperty(i, vr::Prop_ControllerType_String, type, sizeof type);
            system->GetStringTrackedDeviceProperty(i, vr::Prop_ModelNumber_String, model, sizeof model);
            system->GetStringTrackedDeviceProperty(i, vr::Prop_SerialNumber_String, serial, sizeof serial);
            if (!*type || !*model || !*serial || !ftdev::IsHeld(type, model)) {
                devices_.erase(i);
                continue;
            }
            if (devices_[i].serial != serial) devices_[i] = Device{serial};
        }
    }
    if (devices_.empty()) { Close(); return; }
    if (fd_ < 0 && now >= retry_) {
        retry_ = now + 2'000'000'000;
        Start();
    }
    for (int count = 0; fd_ >= 0 && count < 64; ++count) {
        unsigned char packet[257];
        const ssize_t n = recv(fd_, packet, sizeof packet, MSG_DONTWAIT | MSG_TRUNC);
        if (n < 0) break;
        if (!n) { Close(); break; }
        if (n < 2 || size_t(n) > sizeof packet || packet[0] > 1) continue;
        const std::string serial(reinterpret_cast<char *>(packet + 1), n - 1);
        for (auto &[id, d] : devices_) if (d.serial == serial) {
            if (!d.seen) std::printf("space: controller %u grip available\n", id);
            d.seen = now;
            d.down = packet[0];
        }
    }
    for (auto &[id, d] : devices_) {
        if (d.seen && now - d.seen < 750'000'000) continue;
        const float pull = actions.grip(id);
        if (pull >= 0) {
            d.down = pull >= (d.down ? .20f : .65f);
            continue;
        }
        vr::VRControllerState_t state{};
        d.down = vr::VRSystem()->GetControllerState(id, &state, sizeof state) &&
                 (state.ulButtonPressed & vr::ButtonMaskFromId(vr::k_EButton_Grip));
    }
}

}  // namespace grips
