#include "kv/resp.h"

#include <cstddef>
#include <string>
#include <string_view>

#include "check.h"

namespace {

using kv::Command;
using kv::parse_command;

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

}  // namespace

int main() {
  decodes_a_command_and_its_arguments();
  arguments_can_be_empty_or_hold_any_bytes();
  lengths_can_have_several_digits();
  every_shortened_command_is_rejected();
  leftover_bytes_are_rejected();
  wrong_format_is_rejected();
  huge_numbers_are_rejected_safely();
  std::cout << "resp_test: all checks passed\n";
}
