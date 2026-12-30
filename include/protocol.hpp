#pragma once
#include <cctype>
#include <cmath>
#include <optional>
#include <sstream>
#include <string>

enum class CommandType { Data, Get };

struct Command {
    CommandType type;
    int machine;
    double temperature = 0.0;
};

inline constexpr int kMaxMachines = 10000;  // bounds the size of the store

// Accepts "DATA <machine> <temperature>" or "GET <machine>".
inline std::optional<Command> parseCommand(const std::string& line) {
    std::istringstream in(line);
    std::string verb, extra;
    Command c{};
    if (!(in >> verb >> c.machine) || c.machine < 0 || c.machine >= kMaxMachines)
        return std::nullopt;
    // The ID must end here: without this, "DATA 1.5" reads as machine 1, temperature 0.5.
    const int next = in.peek();
    if (next != EOF && !std::isspace(next)) return std::nullopt;
    if (verb == "DATA") {
        c.type = CommandType::Data;
        if (!(in >> c.temperature) || !std::isfinite(c.temperature)) return std::nullopt;
    } else if (verb == "GET") {
        c.type = CommandType::Get;
    } else {
        return std::nullopt;
    }
    if (in >> extra) return std::nullopt;
    return c;
}
