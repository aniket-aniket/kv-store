#include <cstdint>
#include <limits>
#include <string>

#include "check.h"
#include "kv/resp.h"

namespace {

using kv::encode_bulk_string;
using kv::encode_error;
using kv::encode_integer;
using kv::encode_null;
using kv::encode_simple_string;

void encodes_statuses_and_errors() {
  CHECK(encode_simple_string("OK") == "+OK\r\n");
  CHECK(encode_error("ERR no such command") == "-ERR no such command\r\n");
}

void text_cannot_start_a_second_reply() {
  CHECK(encode_error("ERR bad\r\n+OK") == "-ERR bad  +OK\r\n");
  CHECK(encode_simple_string("a\rb\nc") == "+a b c\r\n");
}

void encodes_integers() {
  CHECK(encode_integer(0) == ":0\r\n");
  CHECK(encode_integer(-42) == ":-42\r\n");
  CHECK(encode_integer(std::numeric_limits<std::int64_t>::max()) ==
        ":9223372036854775807\r\n");
  CHECK(encode_integer(std::numeric_limits<std::int64_t>::min()) ==
        ":-9223372036854775808\r\n");
}

void bulk_strings_keep_every_byte() {
  CHECK(encode_bulk_string("Ada") == "$3\r\nAda\r\n");
  const std::string value("a\0\r\nb", 5);
  CHECK(encode_bulk_string(value) == "$5\r\n" + value + "\r\n");
}

void null_differs_from_an_empty_string() {
  CHECK(encode_null() == "$-1\r\n");
  CHECK(encode_bulk_string("") == "$0\r\n\r\n");
}

void the_parser_can_read_encoded_strings() {
  const std::string value(1234, 'x');
  CHECK(kv::parse_command("*2\r\n" + encode_bulk_string("ECHO") +
                          encode_bulk_string(value)) ==
        (kv::Command{"ECHO", value}));
}

}  // namespace

int main() {
  encodes_statuses_and_errors();
  text_cannot_start_a_second_reply();
  encodes_integers();
  bulk_strings_keep_every_byte();
  null_differs_from_an_empty_string();
  the_parser_can_read_encoded_strings();
  std::cout << "resp_writer_test: all checks passed\n";
}
