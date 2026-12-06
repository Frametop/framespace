// ft-space's commands, read (commands.h).
#include "commands.h"

#include "../avatar/modelfile.h"

#include <cmath>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace spacecmd {

const char *const kUsage = "add NAME PATH|move NAME X Y Z [YAW [SCALE]]|front NAME|remove NAME|list|state|quit";

namespace {

constexpr double kPi = 3.14159265358979323846;

bool Number(const std::string &token, double &out) {
    if (token.empty()) return false;
    char *end = nullptr;
    out = std::strtod(token.c_str(), &end);
    return end && *end == 0 && std::isfinite(out);
}

Command Bad(const std::string &why) {
    Command c;
    c.why = why;
    return c;
}

}  // namespace

Command Parse(const std::string &line) {
    std::istringstream in(line);
    std::vector<std::string> words;
    for (std::string w; in >> w;) words.push_back(w);
    if (words.empty()) return Bad("no command");
    const std::string &verb = words[0];
    Command c;
    if (verb == "list" || verb == "state" || verb == "quit") {
        if (words.size() != 1) return Bad(verb + " takes nothing more");
        c.kind = verb == "list" ? Command::kList : verb == "state" ? Command::kState : Command::kQuit;
        return c;
    }
    if (verb != "add" && verb != "move" && verb != "front" && verb != "remove") return Bad("no command called " + verb);
    if (words.size() < 2 || !modelfile::NameOk(words[1])) return Bad(verb + " needs a NAME: lower-case letters, digits, - and _");
    c.name = words[1];
    if (verb == "add") {
        // the path is the rest of the line after the name, spaces and all
        size_t from = 0;
        for (int skip = 0; skip < 2; ++skip) {   // past the verb and the name
            from = line.find_first_not_of(" \t", from);
            from = line.find_first_of(" \t", from);
        }
        from = from == std::string::npos ? from : line.find_first_not_of(" \t", from);
        if (words.size() < 3 || from == std::string::npos) return Bad("add needs a PATH");
        c.kind = Command::kAdd, c.path = line.substr(from);
        return c;
    }
    if (verb == "front" || verb == "remove") {
        if (words.size() != 2) return Bad(verb + " takes a NAME and nothing more");
        c.kind = verb == "front" ? Command::kFront : Command::kRemove;
        return c;
    }
    if (words.size() < 5 || words.size() > 7) return Bad("move takes NAME X Y Z [YAW [SCALE]]");
    double n[5] = {};
    for (size_t i = 2; i < words.size(); ++i)
        if (!Number(words[i], n[i - 2])) return Bad("move: " + words[i] + " isn't a number");
    c.kind = Command::kMove, c.at = {n[0], n[1], n[2]};
    if (words.size() > 5) c.hasYaw = true, c.yaw = n[3] * kPi / 180;
    if (words.size() > 6) c.hasScale = true, c.scale = n[4];
    return c;
}

}  // namespace spacecmd
