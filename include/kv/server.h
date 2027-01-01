#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>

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

// Bytes written to write_fd() come out of read_fd(). Closes both ends.
class Pipe {
 public:
  Pipe();
  ~Pipe();
  Pipe(const Pipe&) = delete;
  Pipe& operator=(const Pipe&) = delete;

  int read_fd() const { return fds_[0]; }
  int write_fd() const { return fds_[1]; }

 private:
  int fds_[2];
};

// Serves clients over TCP, each on its own thread. It listens on 127.0.0.1
// only, so other machines cannot connect: there are no passwords or encryption.
class Server {
 public:
  // Starts listening. Port 0 lets the operating system pick a free port. Throws
  // std::system_error if that fails, for example because the port is in use.
  //
  // This also makes the whole process ignore SIGPIPE. Otherwise, sending to
  // a client that has disconnected would end the program.
  //
  // At most `max_clients` are served at once. Each one costs a thread and an
  // open file, and the operating system limits both.
  explicit Server(std::uint16_t port, std::size_t max_clients = 100);

  // Waits until every client has disconnected, because their threads use this
  // object and the store. The store must therefore outlive the server. Call
  // stop() first to disconnect them instead of waiting for them to leave.
  ~Server();

  std::uint16_t port() const;

  // Waits for a client, starts a thread that answers its commands, and returns
  // without waiting for that thread. If `max_clients` are connected, it first
  // waits for one to leave. Call this from one thread only.
  //
  // Returns false, without serving anyone, once stop() has been called.
  bool serve_next_client(Store& store);

  // Disconnects every client and makes serve_next_client() return false, even
  // if it is waiting. A command that is running still finishes, but its client
  // may not get the reply. Can be called from any thread, but not from a signal
  // handler, because it takes a lock.
  void stop();

 private:
  // Runs on the client's own thread.
  void run_client(std::unique_ptr<Socket> client, Store& store);

  Socket listener_;
  Pipe stop_pipe_;  // Gets a byte when stop() is called, to end a poll().
  const std::size_t max_clients_;

  std::mutex mutex_;  // Protects client_fds_ and stopping_.
  std::condition_variable client_left_;
  std::set<int> client_fds_;  // The socket of every connected client.
  bool stopping_ = false;
};

}  // namespace kv
