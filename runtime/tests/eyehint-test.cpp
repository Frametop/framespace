#include "../eyehint.h"
#include <cassert>
#include <cstdio>
#include <unistd.h>

int main() {
    using namespace eyehint;
    // Steering must hold three seconds; a gap starts the wait again.
    Wait wait;
    assert(!wait.Ready(0, true) && !wait.Ready(2.9, true) && wait.Ready(3, true));
    assert(!wait.Ready(3.1, false) && !wait.Ready(4, true) && wait.Ready(7, true));

    // One hint per tracker run, kept across server restarts.
    char dir[] = "/tmp/eyehint-XXXXXX";
    assert(mkdtemp(dir));
    const std::string path = std::string(dir) + "/hint";
    assert(Due("41:900", path));
    Mark("41:900", path);
    assert(!Due("41:900", path));
    assert(Due("41:950", path) && Due("", path));
    // Without a runtime directory nothing is kept, so it stays due.
    Mark("41:900", "");
    assert(Due("41:900", ""));
    std::remove(path.c_str());
    rmdir(dir);
    std::puts("eyehint: ok");
}
