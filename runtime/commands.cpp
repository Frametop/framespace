// framespace's commands, read (commands.h).
#include "commands.h"

#include "../lib/model/modelfile.h"

#include <cmath>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace spacecmd {

const char *const kUsage =
    "add NAME PATH|move NAME X Y Z [YAW [SCALE]]|front NAME|remove NAME|list|state|scenes|point ID X Y Z DX DY DZ [down]|point ID off|"
    "touch ID X Y Z|touch ID off|input|quit";

bool Number(const std::string &token, double &out) {
    if (token.empty()) return false;
    char *end = nullptr;
    out = std::strtod(token.c_str(), &end);
    return end && *end == 0 && std::isfinite(out);
}

namespace {

Command Bad(const std::string &why) {
    Command c;
    c.why = why;
    return c;
}

// point ID X Y Z DX DY DZ [down], touch ID X Y Z, or either's ID off.
Command Pointing(const std::vector<std::string> &words) {
    const std::string &verb = words[0];
    const bool point = verb == "point";
    const std::string usage = point ? "point takes ID X Y Z DX DY DZ [down], or ID off" : "touch takes ID X Y Z, or ID off";
    double id = 0;
    if (words.size() < 3 || !Number(words[1], id) || id < 0 || id > 1e6 || id != std::floor(id)) return Bad(usage);
    Command c;
    c.kind = point ? Command::kPoint : Command::kTouch, c.id = unsigned(id);
    if (words.size() == 3 && words[2] == "off") return c.off = true, c;
    const size_t numbers = point ? 6 : 3;
    size_t given = words.size() - 2;
    if (point && given == numbers + 1 && words.back() == "down") c.down = true, --given;
    if (given != numbers) return Bad(usage);
    double n[6] = {};
    for (size_t i = 0; i < numbers; ++i)
        if (!Number(words[2 + i], n[i]) || std::fabs(n[i]) > 1000) return Bad(verb + ": " + words[2 + i] + " isn't a number within 1000");
    c.at = {n[0], n[1], n[2]};
    if (point) {
        c.dir = {n[3], n[4], n[5]};
        if (c.dir.norm() < 1e-6) return Bad("point: a direction of no length");
    }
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
    if (verb == "list" || verb == "state" || verb == "quit" || verb == "scenes" || verb == "input") {
        if (words.size() != 1) return Bad(verb + " takes nothing more");
        c.kind = verb == "list" ? Command::kList : verb == "state" ? Command::kState : verb == "scenes" ? Command::kScenes : verb == "input" ? Command::kInput : Command::kQuit;
        return c;
    }
    if (verb == "point" || verb == "touch") return Pointing(words);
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
    if (words.size() > 5) c.hasYaw = true, c.yaw = n[3] * volume::kPi / 180;
    if (words.size() > 6) c.hasScale = true, c.scale = n[4];
    return c;
}

}  // namespace spacecmd
