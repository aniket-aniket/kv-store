#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kv {

// A command name followed by its arguments, for example {"SET", "name", "Ada"}.
using Command = std::vector<std::string>;

// Decodes a RESP array of bulk strings, the format clients send commands in.
// The input must be exactly one complete command. Anything else, including
// a command with bytes missing or left over, returns nullopt.
std::optional<Command> parse_command(std::string_view input);

}  // namespace kv
