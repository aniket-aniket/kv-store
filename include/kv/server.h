#pragma once

#include <cstdint>

#include "kv/store.h"

namespace kv {

// Owns one socket and closes it when it goes out of scope.
class Socket {
 public:
  explicit Socket(int fd) : fd_(fd) {}
  ~Socket();

  // A copy would close the same socket a second time.
  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;

  int fd() const { return fd_; }

 private:
  int fd_;
};

// Serves clients over TCP, one at a time. It listens on 127.0.0.1 only, so
// other machines cannot connect: there are no passwords or encryption.
class Server {
 public:
  // Starts listening. Port 0 lets the operating system pick a free port. Throws
  // std::system_error if that fails, for example because the port is in use.
  //
  // This also makes the whole process ignore SIGPIPE. Otherwise, sending to
  // a client that has disconnected would end the program.
  explicit Server(std::uint16_t port);

  std::uint16_t port() const;

  // Waits for a client, then answers its commands until it disconnects or sends
  // invalid input. Other clients wait in a queue until this returns.
  void serve_one_client(Store& store);

 private:
  Socket listener_;
};

}  // namespace kv
