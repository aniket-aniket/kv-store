#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "check.h"
#include "kv/server.h"

// A client written with plain sockets. Apart from kv::Socket, which closes the
// connection, it shares no code with the server.
class Client {
 public:
  explicit Client(std::uint16_t port)
      : socket_(socket(AF_INET, SOCK_STREAM, 0)) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(socket_.fd(), reinterpret_cast<const sockaddr*>(&address),
                  sizeof(address)) == 0);
  }

  // For a server inside the test program. Create the client after the server,
  // so it disconnects first: the server's destructor waits for that.
  explicit Client(const kv::Server& server) : Client(server.port()) {}

  void send(const std::string& bytes) {
    CHECK(::send(socket_.fd(), bytes.data(), bytes.size(), 0) ==
          static_cast<ssize_t>(bytes.size()));
  }

  void finish_sending() { CHECK(shutdown(socket_.fd(), SHUT_WR) == 0); }

  // Reads exactly `size` bytes, or fewer if the server disconnects first.
  std::string receive(std::size_t size) {
    std::string bytes(size, '\0');
    const ssize_t count =
        recv(socket_.fd(), &bytes[0], bytes.size(), MSG_WAITALL);
    CHECK(count >= 0);
    bytes.resize(static_cast<std::size_t>(count));
    return bytes;
  }

  // Waits up to 100 ms for the server to send something.
  bool has_reply() {
    pollfd waiting{socket_.fd(), POLLIN, 0};
    return poll(&waiting, 1, 100) == 1;
  }

  // Reads until the server disconnects.
  std::string receive_all() { return receive(100000); }

 private:
  kv::Socket socket_;
};
