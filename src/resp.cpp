#include "kv/resp.h"

#include <charconv>
#include <cstddef>
#include <system_error>
#include <utility>

namespace kv {
namespace {

constexpr std::string_view kLineEnd = "\r\n";

// The read functions below share these rules: on kCommand they remove what they
// read from the front of `input`; on any other result the caller must stop.

// Reads a line such as "*3\r\n" or "$5\r\n" and stores its number. `type` is
// the expected first character.
ReadStatus read_header(std::string_view& input, char type,
                       std::size_t& number) {
  if (input.empty()) return ReadStatus::kNeedMore;
  if (input.front() != type) return ReadStatus::kInvalid;
  const std::size_t line_end = input.find(kLineEnd);
  if (line_end == std::string_view::npos) return ReadStatus::kNeedMore;

  const std::string_view digits = input.substr(1, line_end - 1);
  const char* const digits_end = digits.data() + digits.size();
  const auto result = std::from_chars(digits.data(), digits_end, number);
  // The second check rejects lines with text after the number, like "3x".
  if (result.ec != std::errc() || result.ptr != digits_end) {
    return ReadStatus::kInvalid;
  }

  input.remove_prefix(line_end + kLineEnd.size());
  return ReadStatus::kCommand;
}

// Reads one string such as "$3\r\nGET\r\n".
ReadStatus read_bulk_string(std::string_view& input, std::string& value) {
  std::size_t length = 0;
  const ReadStatus status = read_header(input, '$', length);
  if (status != ReadStatus::kCommand) return status;

  // Two checks, because `length + 2` could overflow for a huge length.
  if (length > input.size()) return ReadStatus::kNeedMore;
  const std::string_view after = input.substr(length);
  if (after.size() < kLineEnd.size()) return ReadStatus::kNeedMore;
  if (after.substr(0, kLineEnd.size()) != kLineEnd) return ReadStatus::kInvalid;

  value = input.substr(0, length);
  input = after.substr(kLineEnd.size());
  return ReadStatus::kCommand;
}

// Reads one whole command.
ReadStatus read_command(std::string_view& input, Command& command) {
  std::size_t count = 0;
  const ReadStatus status = read_header(input, '*', count);
  if (status != ReadStatus::kCommand) return status;

  // The count comes from the client, so do not reserve memory based on it.
  Command arguments;
  for (std::size_t i = 0; i < count; ++i) {
    std::string argument;
    const ReadStatus argument_status = read_bulk_string(input, argument);
    if (argument_status != ReadStatus::kCommand) return argument_status;
    arguments.push_back(std::move(argument));
  }
  command = std::move(arguments);
  return ReadStatus::kCommand;
}

}  // namespace

std::optional<Command> parse_command(std::string_view input) {
  Command command;
  if (read_command(input, command) != ReadStatus::kCommand) return std::nullopt;
  if (!input.empty()) return std::nullopt;
  return command;
}

void CommandReader::append(std::string_view bytes) { buffer_.append(bytes); }

ReadStatus CommandReader::next(Command& command) {
  // Always start from the front of the buffer. If the command is incomplete,
  // the buffer is left alone and the next call tries again with more bytes.
  std::string_view unread = buffer_;
  const ReadStatus status = read_command(unread, command);
  if (status == ReadStatus::kCommand) {
    buffer_.erase(0, buffer_.size() - unread.size());
  }
  return status;
}

}  // namespace kv
