#include "kv/server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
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

int accept_client(int listener) {
  while (true) {
    const int fd = accept(listener, nullptr, nullptr);
    // This client gave up while it was in the queue, so wait for the next one.
    if (fd == -1 && errno == ECONNABORTED) continue;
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

}  // namespace

Socket::~Socket() {
  if (fd_ != -1) close(fd_);
}

Server::Server(std::uint16_t port)
    : listener_(check(socket(AF_INET, SOCK_STREAM, 0), "socket")) {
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
}

std::uint16_t Server::port() const {
  sockaddr_in address{};
  socklen_t size = sizeof(address);
  check(getsockname(listener_.fd(), reinterpret_cast<sockaddr*>(&address),
                    &size),
        "getsockname");
  return ntohs(address.sin_port);
}

void Server::serve_one_client(Store& store) {
  const Socket client(accept_client(listener_.fd()));
  CommandReader reader;
  char bytes[4096];
  while (true) {
    // Waits until some bytes arrive. 0 means the client has finished sending
    // and -1 that the connection broke; either way, only this client is done.
    const ssize_t count = recv(client.fd(), bytes, sizeof(bytes), 0);
    if (count <= 0) return;
    reader.append({bytes, static_cast<std::size_t>(count)});

    // Those bytes may complete no command, one, or several.
    Command command;
    ReadStatus status = reader.next(command);
    while (status == ReadStatus::kCommand) {
      if (!send_all(client.fd(), execute(std::move(command), store))) return;
      status = reader.next(command);
    }
    if (status == ReadStatus::kInvalid) {
      send_all(client.fd(), encode_error("ERR invalid or too large command"));
      return;
    }
  }
}

}  // namespace kv
