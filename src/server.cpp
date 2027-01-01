#include "kv/server.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#include "kv/execute.h"
#include "kv/resp.h"

namespace kv {
namespace {

// Most system calls return -1 on failure and put the reason in errno.
int check(int result, const char* call) {
  if (result == -1) {
    throw std::system_error(errno, std::generic_category(), call);
  }
  return result;
}

// Returns the next client's socket, or -1 if `stop_fd` has a byte to read.
int accept_client(int listener, int stop_fd) {
  while (true) {
    // accept() can only wait for a client. poll() waits for either event.
    pollfd events[] = {{listener, POLLIN, 0}, {stop_fd, POLLIN, 0}};
    const int ready = poll(events, 2, -1);
    if (ready == -1 && errno == EINTR) continue;
    check(ready, "poll");
    if (events[1].revents != 0) return -1;

    const int fd = accept(listener, nullptr, nullptr);
    // This client gave up while it was in the queue, so wait for the next one.
    if (fd == -1 && (errno == ECONNABORTED || errno == EAGAIN)) continue;
    return check(fd, "accept");
  }
}

// send() may accept only some of the bytes, so repeat until all are sent.
// Returns false if the client has gone.
bool send_all(int fd, std::string_view bytes) {
  while (!bytes.empty()) {
    const ssize_t sent = send(fd, bytes.data(), bytes.size(), 0);
    if (sent == -1) return false;
    bytes.remove_prefix(static_cast<std::size_t>(sent));
  }
  return true;
}

// Answers one client's commands until it disconnects or sends invalid input.
void answer_commands(int client, Store& store) {
  CommandReader reader;
  char bytes[4096];
  while (true) {
    // Waits until some bytes arrive. 0 means the client has finished sending
    // and -1 that the connection broke; either way, only this client is done.
    const ssize_t count = recv(client, bytes, sizeof(bytes), 0);
    if (count <= 0) return;
    reader.append({bytes, static_cast<std::size_t>(count)});

    // Those bytes may complete no command, one, or several.
    Command command;
    ReadStatus status = reader.next(command);
    while (status == ReadStatus::kCommand) {
      if (!send_all(client, execute(std::move(command), store))) return;
      status = reader.next(command);
    }
    if (status == ReadStatus::kInvalid) {
      send_all(client, encode_error("ERR invalid or too large command"));
      return;
    }
  }
}

}  // namespace

Socket::~Socket() {
  if (fd_ != -1) close(fd_);
}

Pipe::Pipe() { check(pipe(fds_), "pipe"); }

Pipe::~Pipe() {
  close(fds_[0]);
  close(fds_[1]);
}

Server::Server(std::uint16_t port, std::size_t max_clients)
    : listener_(check(socket(AF_INET, SOCK_STREAM, 0), "socket")),
      max_clients_(max_clients) {
  std::signal(SIGPIPE, SIG_IGN);

  // After a restart, old connections can hold the port for a minute or so. This
  // lets the new server use it anyway.
  const int on = 1;
  check(setsockopt(listener_.fd(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)),
        "setsockopt");

  // The network byte order may differ from this machine's; hton* converts.
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  check(bind(listener_.fd(), reinterpret_cast<const sockaddr*>(&address),
             sizeof(address)),
        "bind");
  check(listen(listener_.fd(), SOMAXCONN), "listen");

  // A client can give up between poll() and accept(). Without this, accept()
  // would then wait for another client and would not notice stop().
  check(fcntl(listener_.fd(), F_SETFL, O_NONBLOCK), "fcntl");
}

Server::~Server() {
  std::unique_lock lock(mutex_);
  client_left_.wait(lock, [&] { return client_fds_.empty(); });
}

std::uint16_t Server::port() const {
  sockaddr_in address{};
  socklen_t size = sizeof(address);
  check(getsockname(listener_.fd(), reinterpret_cast<sockaddr*>(&address),
                    &size),
        "getsockname");
  return ntohs(address.sin_port);
}

bool Server::serve_next_client(Store& store) {
  {
    std::unique_lock lock(mutex_);
    client_left_.wait(
        lock, [&] { return stopping_ || client_fds_.size() < max_clients_; });
    if (stopping_) return false;
  }
  const int fd = accept_client(listener_.fd(), stop_pipe_.read_fd());
  if (fd == -1) return false;
  auto client = std::make_unique<Socket>(fd);
  // On macOS the client's socket copies the listener's O_NONBLOCK. Its thread
  // relies on recv() and send() waiting, so turn that off.
  check(fcntl(fd, F_SETFL, 0), "fcntl");

  // The new thread needs this lock to remove itself from the set, so it cannot
  // do that before it has been added.
  std::lock_guard lock(mutex_);
  // stop() may have run since accept_client() returned. It did not see this
  // client, so nothing else would disconnect it.
  if (stopping_) return false;
  std::thread(&Server::run_client, this, std::move(client), std::ref(store))
      .detach();
  client_fds_.insert(fd);
  return true;
}

void Server::stop() {
  std::lock_guard lock(mutex_);
  if (stopping_) return;
  stopping_ = true;
  // Wakes each client's thread, whether it is waiting in recv() or in send().
  // The thread then finishes as if the client had left, and closes the socket.
  for (const int fd : client_fds_) shutdown(fd, SHUT_RDWR);
  // serve_next_client() may be waiting for a client, and this wakes it. If it is
  // waiting for a free place instead, the clients that now leave wake it.
  check(static_cast<int>(write(stop_pipe_.write_fd(), "x", 1)), "write");
}

void Server::run_client(std::unique_ptr<Socket> client, Store& store) {
  answer_commands(client->fd(), store);

  // Notify while holding the lock. After it is released, the destructor may
  // finish, and then client_left_ no longer exists.
  std::lock_guard lock(mutex_);
  // Remove the socket from the set before closing it. The operating system can
  // reuse its number at once, and stop() would then shut down the wrong one.
  client_fds_.erase(client->fd());
  client.reset();
  client_left_.notify_one();
}

}  // namespace kv
