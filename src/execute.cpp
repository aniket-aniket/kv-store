#include "kv/execute.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace kv {
namespace {

// Long enough for any real command name. An unknown name is repeated in the
// error, and without a limit a client could make that reply very large.
constexpr std::size_t kMaxNameInError = 64;

// Command names are not case-sensitive: "get" and "GET" are the same.
std::string to_upper(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
    return static_cast<char>(std::toupper(c));
  });
  return text;
}

std::string wrong_argument_count(const std::string& name) {
  return encode_error("ERR wrong number of arguments for '" + name +
                      "' command");
}

// In the functions below, command[0] is the name and the arguments follow it.

// PING checks that the server is alive. It can carry a message to send back.
std::string ping(const Command& command) {
  if (command.size() > 2) return wrong_argument_count("PING");
  if (command.size() == 2) return encode_bulk_string(command[1]);
  return encode_simple_string("PONG");
}

std::string get(const Command& command, const Store& store) {
  if (command.size() != 2) return wrong_argument_count("GET");
  const std::optional<std::string> value = store.get(command[1]);
  return value ? encode_bulk_string(*value) : encode_null();
}

// Redis also accepts options after the value, such as an expiry time. They are
// not supported yet, so they are an error rather than silently ignored.
std::string set(Command& command, Store& store) {
  if (command.size() != 3) return wrong_argument_count("SET");
  store.set(std::move(command[1]), std::move(command[2]));
  return encode_simple_string("OK");
}

// Replies with how many keys were removed. Each key is removed separately, so
// another client may see some of them gone and others still there.
std::string del(const Command& command, Store& store) {
  if (command.size() < 2) return wrong_argument_count("DEL");
  std::int64_t removed = 0;
  for (std::size_t i = 1; i < command.size(); ++i) {
    if (store.del(command[i])) ++removed;
  }
  return encode_integer(removed);
}

}  // namespace

std::string execute(Command command, Store& store) {
  const std::string name = to_upper(command[0]);
  if (name == "PING") return ping(command);
  if (name == "GET") return get(command, store);
  if (name == "SET") return set(command, store);
  if (name == "DEL") return del(command, store);
  return encode_error("ERR unknown command '" +
                      command[0].substr(0, kMaxNameInError) + "'");
}

}  // namespace kv
