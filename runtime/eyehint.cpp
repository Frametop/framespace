#include "eyehint.h"

#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <sstream>

namespace eyehint {

std::string TrackerRun() {
    DIR *proc = opendir("/proc");
    if (!proc) return "";
    std::string run;
    while (dirent *d = readdir(proc)) {
        const std::string pid = d->d_name;
        if (pid.find_first_not_of("0123456789") != std::string::npos) continue;
        std::ifstream comm("/proc/" + pid + "/comm");
        std::string name;
        if (!std::getline(comm, name) || name != "eyetracking") continue;
        // The start time is field 22, after the parenthesised name.
        std::ifstream stat("/proc/" + pid + "/stat");
        std::string line;
        if (!std::getline(stat, line)) continue;
        const auto close = line.rfind(')');
        if (close == std::string::npos) continue;
        std::istringstream rest(line.substr(close + 2));
        std::string field;
        for (int i = 3; i <= 22 && rest >> field; ++i) {}
        run = pid + ":" + field;
        break;
    }
    closedir(proc);
    return run;
}

std::string Path() {
    const char *dir = std::getenv("XDG_RUNTIME_DIR");
    return dir && *dir ? std::string(dir) + "/framespace-eye-hint" : "";
}

bool Due(const std::string &run, const std::string &path) {
    std::ifstream in(path);
    std::string last;
    return !std::getline(in, last) || last != run;
}

void Mark(const std::string &run, const std::string &path) {
    if (!path.empty()) std::ofstream(path, std::ios::trunc) << run << "\n";
}

} // namespace eyehint
