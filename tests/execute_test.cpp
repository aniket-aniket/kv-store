#include "kv/execute.h"

#include <string>

#include "check.h"

namespace {

using kv::execute;

void ping_replies() {
  kv::Store store;
  CHECK(execute({"PING"}, store) == "+PONG\r\n");
  CHECK(execute({"PING", "hello"}, store) == "$5\r\nhello\r\n");
}

void set_then_get_returns_the_value() {
  kv::Store store;
  const std::string value("a\0\r\nb", 5);
  CHECK(execute({"SET", "name", value}, store) == "+OK\r\n");
  CHECK(store.get("name") == value);
  CHECK(execute({"GET", "name"}, store) == "$5\r\n" + value + "\r\n");
}

void missing_and_empty_values_differ() {
  kv::Store store;
  CHECK(execute({"GET", "name"}, store) == "$-1\r\n");
  store.set("name", "");
  CHECK(execute({"GET", "name"}, store) == "$0\r\n\r\n");
}

void del_counts_only_keys_that_existed() {
  kv::Store store;
  store.set("a", "1");
  store.set("b", "2");
  store.set("c", "3");
  CHECK(execute({"DEL", "a", "missing", "b", "a"}, store) == ":2\r\n");
  CHECK(!store.get("a"));
  CHECK(!store.get("b"));
  CHECK(store.get("c") == "3");
}

void only_the_command_name_ignores_case() {
  kv::Store store;
  CHECK(execute({"sEt", "Key", "Value"}, store) == "+OK\r\n");
  CHECK(execute({"get", "Key"}, store) == "$5\r\nValue\r\n");
  CHECK(execute({"get", "key"}, store) == "$-1\r\n");
}

std::string count_error(const std::string& name) {
  return "-ERR wrong number of arguments for '" + name + "' command\r\n";
}

void wrong_argument_counts_change_nothing() {
  kv::Store store;
  store.set("name", "Ada");
  CHECK(execute({"PING", "a", "b"}, store) == count_error("PING"));
  CHECK(execute({"GET"}, store) == count_error("GET"));
  CHECK(execute({"GET", "name", "b"}, store) == count_error("GET"));
  CHECK(execute({"SET", "name"}, store) == count_error("SET"));
  CHECK(execute({"SET", "name", "Bob", "NX"}, store) == count_error("SET"));
  CHECK(execute({"DEL"}, store) == count_error("DEL"));
  CHECK(store.get("name") == "Ada");
  CHECK(store.size() == 1);
}

void unknown_commands_get_one_short_error() {
  kv::Store store;
  CHECK(execute({"FLY", "x"}, store) == "-ERR unknown command 'FLY'\r\n");
  CHECK(execute({"a\r\n+OK"}, store) == "-ERR unknown command 'a  +OK'\r\n");
  CHECK(execute({std::string(100000, 'x')}, store) ==
        "-ERR unknown command '" + std::string(64, 'x') + "'\r\n");
}

// The path a server will use: bytes in, commands out, replies back.
void runs_commands_from_the_reader() {
  kv::Store store;
  kv::CommandReader reader;
  reader.append(
      "*3\r\n$3\r\nSET\r\n$4\r\nname\r\n$3\r\nAda\r\n"
      "*2\r\n$3\r\nGET\r\n$4\r\nname\r\n");
  std::string replies;
  kv::Command command;
  while (reader.next(command) == kv::ReadStatus::kCommand) {
    replies += execute(command, store);
  }
  CHECK(replies == "+OK\r\n$3\r\nAda\r\n");
}

}  // namespace

int main() {
  ping_replies();
  set_then_get_returns_the_value();
  missing_and_empty_values_differ();
  del_counts_only_keys_that_existed();
  only_the_command_name_ignores_case();
  wrong_argument_counts_change_nothing();
  unknown_commands_get_one_short_error();
  runs_commands_from_the_reader();
  std::cout << "execute_test: all checks passed\n";
}
