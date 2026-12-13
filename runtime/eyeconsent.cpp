#include "eyeconsent.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ctime>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace eyeconsent {
namespace {

const std::string &Executable() {
    static const std::string path = [] {
        char name[4096];
        auto n = readlink("/proc/self/exe", name, sizeof name);
        return n > 0 && n < ssize_t(sizeof name) ? std::string(name, n) : std::string();
    }();
    return path;
}

const std::string &Name() {
    static const std::string name = [] {
        unsigned long long id = 14695981039346656037ULL;
        for (unsigned char c : Executable()) id = (id ^ c) * 1099511628211ULL;
        return "framespace-eyes-" + std::to_string(id);
    }();
    return name;
}

struct File {
    int fd;
    ~File() { if (fd >= 0) close(fd); }
};

int Directory() {
    const char *dir = getenv("XDG_RUNTIME_DIR");
    if (!dir || dir[0] != '/' || Executable().empty()) return -1;
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    if (fd >= 0 && (!fstat(fd, &st) && st.st_uid == geteuid() && !(st.st_mode & 0077))) return fd;
    if (fd >= 0) close(fd);
    return -1;
}

const char *Label(Grant g) {
    if (g == Grant::Steam) return "steam";
    return g == Grant::Steer ? "steer" : g == Grant::Shadow ? "shadow" : "off";
}

int64_t BootSeconds() {
    timespec now{};
    return clock_gettime(CLOCK_BOOTTIME,&now) == 0 ? now.tv_sec : -1;
}

std::string Record(Grant g, int64_t stamp) {
    return std::to_string(stamp) + "\n" + Label(g) + "\n" + Executable() + "\n";
}

}  // namespace

Grant Read() {
    File dir{Directory()};
    if (dir.fd < 0) return Grant::Off;
    File file{openat(dir.fd, Name().c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
    // Only absence of an override means follow SteamVR. An unreadable,
    // malformed or expired override must never enable sampling.
    if (file.fd < 0) return errno == ENOENT ? Grant::Steam : Grant::Off;
    struct stat st{};
    const auto now = BootSeconds();
    if (fstat(file.fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & 07777) != 0600 || st.st_nlink != 1 || now < 0)
        return Grant::Off;
    char data[4200];
    const auto n = read(file.fd, data, sizeof data);
    if (n <= 0 || n != st.st_size) return Grant::Off;
    int64_t stamp = -1;
    const auto parsed = std::from_chars(data,data+n,stamp);
    if (parsed.ec != std::errc() || stamp < 0 || stamp > now || now-stamp >= 3600) return Grant::Off;
    const std::string record(data, n);
    for (auto g : {Grant::Shadow, Grant::Steer}) if (record == Record(g,stamp)) return g;
    return Grant::Off;
}

int Command(const char *action) {
    const std::string op(action);
    if (op == "status") return std::puts(Label(Read())), 0;
    if (op != "steam" && op != "off" && op != "shadow" && op != "steer") return 2;
    File dir{Directory()};
    if (dir.fd < 0) return std::fprintf(stderr, "framespace: need a private XDG_RUNTIME_DIR\n"), 1;
    if (op == "steam") return unlinkat(dir.fd, Name().c_str(), 0) == 0 || errno == ENOENT ? 0 : 1;
    const Grant grant = op == "off" ? Grant::Off : op == "steer" ? Grant::Steer : Grant::Shadow;
    const auto now = BootSeconds();
    if (now < 0) return 1;
    const auto record = Record(grant,now);
    const auto temp = Name() + "." + std::to_string(getpid());
    File file{openat(dir.fd, temp.c_str(), O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC | O_WRONLY, 0600)};
    if (file.fd < 0) return 1;
    if (write(file.fd, record.data(), record.size()) != ssize_t(record.size()) ||
        renameat(dir.fd,temp.c_str(),dir.fd,Name().c_str())) {
        unlinkat(dir.fd,temp.c_str(),0);
        return 1;
    }
    if (Read() != grant) return 1;
    if (grant == Grant::Off) return 0;
    if (grant == Grant::Steer) std::puts("Screen captures may reveal where you looked.");
    std::printf("FrameSpace eye tracking permission for one hour (%s). Revoke with --eye-consent off.\n", Label(grant));
    return 0;
}

}  // namespace eyeconsent
