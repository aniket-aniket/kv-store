#include "kv/resp.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"

namespace {

using kv::Command;
using kv::CommandReader;
using kv::parse_command;
using kv::ReadStatus;

const std::string kSetCommand =
    "*3\r\n$3\r\nSET\r\n$4\r\nname\r\n$3\r\nAda\r\n";

void decodes_a_command_and_its_arguments() {
  CHECK(parse_command("*1\r\n$4\r\nPING\r\n") == Command{"PING"});
  CHECK(parse_command(kSetCommand) == (Command{"SET", "name", "Ada"}));
}

void arguments_can_be_empty_or_hold_any_bytes() {
  const std::string key("a\0b", 3);
  const std::string value = "\r\n$1\r\n";
  const std::string input = "*4\r\n$3\r\nSET\r\n$3\r\n" + key + "\r\n$6\r\n" +
                            value + "\r\n$0\r\n\r\n";
  CHECK(parse_command(input) == (Command{"SET", key, value, ""}));
}

void lengths_can_have_several_digits() {
  const std::string value(1234, 'x');
  CHECK(parse_command("*1\r\n$1234\r\n" + value + "\r\n") == Command{value});
}

void every_shortened_command_is_rejected() {
  for (std::size_t n = 0; n < kSetCommand.size(); ++n) {
    CHECK(!parse_command(std::string_view(kSetCommand).substr(0, n)));
  }
}

void leftover_bytes_are_rejected() {
  CHECK(!parse_command(kSetCommand + "x"));
  CHECK(!parse_command(kSetCommand + kSetCommand));
}

void wrong_format_is_rejected() {
  CHECK(!parse_command("PING\r\n"));
  CHECK(!parse_command("*1\r\n+PING\r\n"));
  CHECK(!parse_command("*\r\n$4\r\nPING\r\n"));
  CHECK(!parse_command("*1x\r\n$4\r\nPING\r\n"));
  CHECK(!parse_command("*1\r\n$-1\r\n"));
  CHECK(!parse_command("*1\r\n$3\r\nPING\r\n"));
}

void huge_numbers_are_rejected_safely() {
  // The largest 64-bit number, then one that does not fit in 64 bits.
  CHECK(!parse_command("*18446744073709551615\r\n$4\r\nPING\r\n"));
  CHECK(!parse_command("*1\r\n$18446744073709551615\r\nPING\r\n"));
  CHECK(!parse_command("*1\r\n$18446744073709551616\r\nPING\r\n"));
}

void a_command_can_arrive_one_byte_at_a_time() {
  CommandReader reader;
  Command command{"unchanged"};
  for (std::size_t i = 0; i + 1 < kSetCommand.size(); ++i) {
    reader.append(kSetCommand.substr(i, 1));
    CHECK(reader.next(command) == ReadStatus::kNeedMore);
    CHECK(command == Command{"unchanged"});
  }
  reader.append(kSetCommand.substr(kSetCommand.size() - 1));
  CHECK(reader.next(command) == ReadStatus::kCommand);
  CHECK(command == (Command{"SET", "name", "Ada"}));
  CHECK(reader.next(command) == ReadStatus::kNeedMore);
}

void several_commands_can_arrive_together() {
  const std::string ping = "*1\r\n$4\r\nPING\r\n";
  const std::string both = kSetCommand + ping;
  // Cut the two commands at every position, including inside either one.
  for (std::size_t cut = 0; cut <= both.size(); ++cut) {
    CommandReader reader;
    std::vector<Command> commands;
    Command command;
    for (const std::string& piece : {both.substr(0, cut), both.substr(cut)}) {
      reader.append(piece);
      ReadStatus status = reader.next(command);
      while (status == ReadStatus::kCommand) {
        commands.push_back(command);
        status = reader.next(command);
      }
      CHECK(status == ReadStatus::kNeedMore);
    }
    CHECK(commands ==
          (std::vector<Command>{{"SET", "name", "Ada"}, {"PING"}}));
  }
}

void invalid_input_is_not_reported_as_incomplete() {
  for (const char* input : {"PING\r\n", "*1x\r\n", "*1\r\n+", "*1\r\n$-1\r\n",
                            "*1\r\n$3\r\nPING\r\n"}) {
    CommandReader reader;
    Command command;
    reader.append(input);
    CHECK(reader.next(command) == ReadStatus::kInvalid);
    // A valid command afterwards does not hide the error.
    reader.append(kSetCommand);
    CHECK(reader.next(command) == ReadStatus::kInvalid);
  }
}

ReadStatus status_after(std::string_view input) {
  CommandReader reader;
  Command command;
  reader.append(input);
  return reader.next(command);
}

void mistakes_are_found_before_the_line_ends() {
  for (const char* input : {"*x", "*-", "*1x", "*1\rx", "*1\r\n$x",
                            "*1\r\n$3\r\nGETx", "*1\r\n$3\r\nGET\rx"}) {
    CHECK(status_after(input) == ReadStatus::kInvalid);
  }
}

void a_command_must_have_a_name() {
  CHECK(!parse_command("*0\r\n"));
  CHECK(status_after("*0\r\n") == ReadStatus::kInvalid);
}

void the_number_of_arguments_is_limited() {
  std::string input = "*" + std::to_string(kv::kMaxArguments) + "\r\n";
  for (std::size_t i = 0; i < kv::kMaxArguments; ++i) input += "$1\r\nx\r\n";
  CHECK(parse_command(input) == Command(kv::kMaxArguments, "x"));
  // One more is rejected from the count alone, before any argument arrives.
  CHECK(status_after("*" + std::to_string(kv::kMaxArguments + 1)) ==
        ReadStatus::kInvalid);
}

void a_huge_announced_length_is_rejected_at_once() {
  CHECK(status_after("*1\r\n$" + std::to_string(kv::kMaxCommandBytes + 1)) ==
        ReadStatus::kInvalid);
}

// Builds a command that takes up exactly `size` bytes, near the size limit.
std::string command_of_size(std::size_t size) {
  const std::size_t header_bytes = std::string("*1\r\n$1234567\r\n\r\n").size();
  const std::string value(size - header_bytes, 'x');
  const std::string input =
      "*1\r\n$" + std::to_string(value.size()) + "\r\n" + value + "\r\n";
  CHECK(input.size() == size);
  return input;
}

void the_size_of_a_command_is_limited() {
  const std::string largest = command_of_size(kv::kMaxCommandBytes);
  const std::string too_big = command_of_size(kv::kMaxCommandBytes + 1);
  CHECK(parse_command(largest));
  CHECK(!parse_command(too_big));

  // The limit is per command, so another command may follow the largest one.
  CommandReader reader;
  Command command;
  reader.append(largest + kSetCommand);
  CHECK(reader.next(command) == ReadStatus::kCommand);
  CHECK(reader.next(command) == ReadStatus::kCommand);
  CHECK(command == (Command{"SET", "name", "Ada"}));

  // The result is the same whether or not the last byte has arrived.
  CHECK(status_after(too_big) == ReadStatus::kInvalid);
  CHECK(status_after(too_big.substr(0, kv::kMaxCommandBytes)) ==
        ReadStatus::kInvalid);
  CHECK(status_after(largest.substr(0, kv::kMaxCommandBytes - 1)) ==
        ReadStatus::kNeedMore);
}

void several_arguments_count_towards_the_size() {
  // Each argument is allowed on its own, but together they are too big.
  const std::string value(kv::kMaxCommandBytes / 4, 'x');
  std::string input = "*5\r\n";
  for (int i = 0; i < 4; ++i) {
    input += "$" + std::to_string(value.size()) + "\r\n" + value + "\r\n";
  }
  CHECK(status_after(input) == ReadStatus::kInvalid);
}

}  // namespace

int main() {
  decodes_a_command_and_its_arguments();
  arguments_can_be_empty_or_hold_any_bytes();
  lengths_can_have_several_digits();
  every_shortened_command_is_rejected();
  leftover_bytes_are_rejected();
  wrong_format_is_rejected();
  huge_numbers_are_rejected_safely();
  a_command_can_arrive_one_byte_at_a_time();
  several_commands_can_arrive_together();
  invalid_input_is_not_reported_as_incomplete();
  mistakes_are_found_before_the_line_ends();
  a_command_must_have_a_name();
  the_number_of_arguments_is_limited();
  a_huge_announced_length_is_rejected_at_once();
  the_size_of_a_command_is_limited();
  several_arguments_count_towards_the_size();
  std::cout << "resp_test: all checks passed\n";
}
