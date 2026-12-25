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

enum class ReadStatus {
  kCommand,   // A whole command was read.
  kNeedMore,  // Valid so far, but the rest has not arrived yet.
  kInvalid,   // Not valid RESP. More bytes cannot fix it.
};

// Turns a stream of bytes into commands. A network read can return part of
// a command or several commands at once, so this keeps the bytes that have not
// been used yet. Use one reader per client, from one thread at a time.
class CommandReader {
 public:
  // Adds bytes that have just arrived.
  void append(std::string_view bytes);

  // Takes the next command out of the bytes received so far. `command` is
  // changed only when the result is kCommand. After kInvalid there is no safe
  // place to resume, so the caller should stop using this reader.
  ReadStatus next(Command& command);

 private:
  std::string buffer_;
};

}  // namespace kv
