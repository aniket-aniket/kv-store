#include "kv/resp.h"

#include <charconv>
#include <cstddef>
#include <system_error>
#include <utility>

namespace kv {
namespace {

constexpr std::string_view kLineEnd = "\r\n";

// Reads a line such as "*3\r\n" or "$5\r\n" from the front of `input` and
// returns its number. `type` is the expected first character.
std::optional<std::size_t> read_header(std::string_view& input, char type) {
  if (input.empty() || input.front() != type) return std::nullopt;
  const std::size_t line_end = input.find(kLineEnd);
  if (line_end == std::string_view::npos) return std::nullopt;

  const std::string_view digits = input.substr(1, line_end - 1);
  const char* const digits_end = digits.data() + digits.size();
  std::size_t number = 0;
  const auto result = std::from_chars(digits.data(), digits_end, number);
  // The second check rejects lines with text after the number, like "3x".
  if (result.ec != std::errc() || result.ptr != digits_end) return std::nullopt;

  input.remove_prefix(line_end + kLineEnd.size());
  return number;
}

// Reads one string such as "$3\r\nGET\r\n" from the front of `input`.
std::optional<std::string> read_bulk_string(std::string_view& input) {
  const auto length = read_header(input, '$');
  if (!length || *length > input.size()) return std::nullopt;

  std::string value(input.substr(0, *length));
  input.remove_prefix(*length);
  if (input.substr(0, kLineEnd.size()) != kLineEnd) return std::nullopt;
  input.remove_prefix(kLineEnd.size());
  return value;
}

}  // namespace

std::optional<Command> parse_command(std::string_view input) {
  const auto count = read_header(input, '*');
  if (!count) return std::nullopt;

  // The count comes from the client, so do not reserve memory based on it.
  Command command;
  for (std::size_t i = 0; i < *count; ++i) {
    auto argument = read_bulk_string(input);
    if (!argument) return std::nullopt;
    command.push_back(std::move(*argument));
  }
  if (!input.empty()) return std::nullopt;
  return command;
}

}  // namespace kv
