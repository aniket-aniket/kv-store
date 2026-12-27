#include "kv/resp.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <system_error>
#include <utility>

namespace kv {
namespace {

constexpr std::string_view kLineEnd = "\r\n";

// The read functions below share these rules: on kCommand they remove what they
// read from the front of `input`; on any other result the caller must stop.

// Reads "\r\n". A wrong byte is reported at once, even if it is the only one.
ReadStatus read_line_end(std::string_view& input) {
  const std::string_view start = input.substr(0, kLineEnd.size());
  if (start != kLineEnd.substr(0, start.size())) return ReadStatus::kInvalid;
  if (start.size() < kLineEnd.size()) return ReadStatus::kNeedMore;
  input.remove_prefix(kLineEnd.size());
  return ReadStatus::kCommand;
}

// Reads a line such as "*3\r\n" or "$5\r\n" and stores its number. `type` is
// the expected first character and `max` is the largest number allowed.
ReadStatus read_header(std::string_view& input, char type, std::size_t max,
                       std::size_t& number) {
  if (input.empty()) return ReadStatus::kNeedMore;
  if (input.front() != type) return ReadStatus::kInvalid;
  input.remove_prefix(1);
  if (input.empty()) return ReadStatus::kNeedMore;

  // from_chars stops at the first character that is not a digit. Some digits
  // may not have arrived yet, but more digits never make the number smaller,
  // so it is safe to compare it with the limit already.
  const char* const begin = input.data();
  const auto result = std::from_chars(begin, begin + input.size(), number);
  if (result.ec != std::errc() || number > max) return ReadStatus::kInvalid;

  input.remove_prefix(static_cast<std::size_t>(result.ptr - begin));
  return read_line_end(input);
}

// Reads one string such as "$3\r\nGET\r\n".
ReadStatus read_bulk_string(std::string_view& input, std::string& value) {
  std::size_t length = 0;
  const ReadStatus status = read_header(input, '$', kMaxCommandBytes, length);
  if (status != ReadStatus::kCommand) return status;

  if (length > input.size()) return ReadStatus::kNeedMore;
  value = input.substr(0, length);
  input.remove_prefix(length);
  return read_line_end(input);
}

// Reads one whole command.
ReadStatus read_command(std::string_view& input, Command& command) {
  std::size_t count = 0;
  const ReadStatus status = read_header(input, '*', kMaxArguments, count);
  if (status != ReadStatus::kCommand) return status;
  // Without this, every caller would have to check that there is a name.
  if (count == 0) return ReadStatus::kInvalid;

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

// Builds a reply that is a single line. Without the replacement, text that came
// from a client could end the line early and look like a second reply.
std::string encode_line(char type, std::string_view text) {
  std::string line(text);
  std::replace(line.begin(), line.end(), '\r', ' ');
  std::replace(line.begin(), line.end(), '\n', ' ');
  line.insert(line.begin(), type);
  line.append(kLineEnd);
  return line;
}

}  // namespace

std::optional<Command> parse_command(std::string_view input) {
  if (input.size() > kMaxCommandBytes) return std::nullopt;
  Command command;
  if (read_command(input, command) != ReadStatus::kCommand) return std::nullopt;
  if (!input.empty()) return std::nullopt;
  return command;
}

void CommandReader::append(std::string_view bytes) { buffer_.append(bytes); }

ReadStatus CommandReader::next(Command& command) {
  // Always start from the front of the buffer. If the command is incomplete,
  // the buffer is left alone and the next call tries again with more bytes.
  // Bytes past the size limit cannot belong to this command, so hide them.
  const std::string_view window =
      std::string_view(buffer_).substr(0, kMaxCommandBytes);
  std::string_view unread = window;
  const ReadStatus status = read_command(unread, command);
  if (status == ReadStatus::kCommand) {
    buffer_.erase(0, window.size() - unread.size());
  }
  // The window is full, so even the largest allowed command would have ended.
  if (status == ReadStatus::kNeedMore && window.size() == kMaxCommandBytes) {
    return ReadStatus::kInvalid;
  }
  return status;
}

std::string encode_simple_string(std::string_view text) {
  return encode_line('+', text);
}

std::string encode_error(std::string_view message) {
  return encode_line('-', message);
}

std::string encode_integer(std::int64_t number) {
  return encode_line(':', std::to_string(number));
}

std::string encode_bulk_string(std::string_view value) {
  std::string reply = encode_line('$', std::to_string(value.size()));
  reply.append(value);
  reply.append(kLineEnd);
  return reply;
}

// RESP version 2 has no separate type for null: it is sent as a bulk string
// with length -1. (Version 3 adds one, but clients have to ask for it.)
std::string encode_null() { return encode_line('$', "-1"); }

}  // namespace kv
