#include "kv/server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <thread>

#include "check.h"

namespace {

// A client written with plain sockets, so it shares no code with the server.
//
// The operating system completes connections and stores a small amount of data
// before the server asks for either. So a test can connect and send first, and
// only then let the server accept that client.
//
// Create clients after the server, so they disconnect before it is destroyed:
// the server's destructor waits for them.
class Client {
 public:
  explicit Client(const kv::Server& server)
      : socket_(socket(AF_INET, SOCK_STREAM, 0)) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(server.port());
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(socket_.fd(), reinterpret_cast<const sockaddr*>(&address),
                  sizeof(address)) == 0);
  }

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

const std::string kPing = "*1\r\n$4\r\nPING\r\n";
const std::string kPong = "+PONG\r\n";

// The client waits for each reply before it sends more, as redis-cli does, so
// the server has to reply while the connection is still open.
void answers_ping_while_connected() {
  kv::Store store;
  kv::Server server(0);
  Client client(server);
  server.serve_next_client(store);
  for (int i = 0; i < 2; ++i) {
    client.send(kPing);
    CHECK(client.receive(kPong.size()) == kPong);
  }
}

void answers_several_commands_sent_at_once() {
  kv::Store store;
  kv::Server server(0);
  // Larger than the server's read buffer, so it arrives in several pieces.
  const std::string value(10000, 'x');
  Client client(server);
  client.send("*3\r\n$3\r\nSET\r\n$1\r\nk\r\n$10000\r\n" + value + "\r\n" +
              "*2\r\n$3\r\nGET\r\n$1\r\nk\r\n" + kPing);
  client.finish_sending();
  server.serve_next_client(store);
  CHECK(client.receive_all() ==
        "+OK\r\n$10000\r\n" + value + "\r\n" + kPong);
}

void invalid_input_gets_an_error_and_a_disconnect() {
  kv::Store store;
  kv::Server server(0);
  Client client(server);
  client.send(kPing + "hello\r\n");
  server.serve_next_client(store);
  // The client has not finished, so this returns only if the server hangs up.
  CHECK(client.receive_all() ==
        kPong + "-ERR invalid or too large command\r\n");
}

// Without protection from SIGPIPE, this ends the whole test program.
void survives_a_client_that_leaves_early() {
  kv::Store store;
  kv::Server server(0);
  {
    Client client(server);
    std::string pings;
    for (int i = 0; i < 1000; ++i) pings += kPing;
    client.send(pings);
  }
  server.serve_next_client(store);

  Client next(server);
  next.send(kPing);
  next.finish_sending();
  server.serve_next_client(store);
  CHECK(next.receive_all() == kPong);
}

void a_port_in_use_is_an_error() {
  kv::Server server(0);
  bool failed = false;
  try {
    kv::Server second(server.port());
  } catch (const std::system_error&) {
    failed = true;
  }
  CHECK(failed);
}

// The side that disconnects first keeps the port busy for a while afterwards.
void a_restarted_server_can_use_the_same_port() {
  kv::Store store;
  std::uint16_t port = 0;
  {
    kv::Server server(0);
    port = server.port();
    Client client(server);
    client.send("hello\r\n");  // Invalid, so the server disconnects first.
    server.serve_next_client(store);
    client.receive_all();
  }
  kv::Server restarted(port);
  CHECK(restarted.port() == port);
}

// Both clients stay connected, so a server that finishes with one before it
// starts the next would never answer the second. The test would then time out.
void serves_clients_at_the_same_time() {
  kv::Store store;
  kv::Server server(0);
  Client first(server);
  server.serve_next_client(store);
  Client second(server);
  server.serve_next_client(store);

  second.send("*3\r\n$3\r\nSET\r\n$1\r\nk\r\n$3\r\nAda\r\n");
  CHECK(second.receive(5) == "+OK\r\n");
  first.send("*2\r\n$3\r\nGET\r\n$1\r\nk\r\n");
  CHECK(first.receive(9) == "$3\r\nAda\r\n");
}

void a_client_over_the_limit_waits_for_a_place() {
  kv::Store store;
  kv::Server server(0, 1);
  std::optional<Client> first(server);
  server.serve_next_client(store);

  Client second(server);
  second.send(kPing);
  std::thread thread([&] { server.serve_next_client(store); });
  CHECK(!second.has_reply());

  first.reset();  // Disconnects, which makes room for the second client.
  CHECK(second.receive(kPong.size()) == kPong);
  thread.join();
}

// If the destructor did not wait, a client's thread could still be using the
// store after it is gone.
void destructor_waits_for_clients_to_leave() {
  kv::Store store;
  std::optional<kv::Server> server(0);
  std::optional<Client> client(*server);
  server->serve_next_client(store);

  std::atomic<bool> client_left{false};
  std::thread thread([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    client_left = true;
    client.reset();
  });
  server.reset();
  CHECK(client_left);
  thread.join();
}

// The client never disconnects, so without stop() the destructor would wait
// forever. The test would then time out.
void stop_disconnects_an_idle_client() {
  kv::Store store;
  kv::Server server(0);
  Client client(server);
  CHECK(server.serve_next_client(store));
  server.stop();
  CHECK(client.receive_all().empty());
  CHECK(!server.serve_next_client(store));
}

// This client asks for far more than the connection can hold and reads none of
// it, so its thread is waiting in send(), not in recv().
void stop_disconnects_a_client_that_does_not_read() {
  kv::Store store;
  store.set("k", std::string(1000000, 'x'));
  std::optional<kv::Server> server(0);
  Client client(*server);
  for (int i = 0; i < 50; ++i) client.send("*2\r\n$3\r\nGET\r\n$1\r\nk\r\n");
  CHECK(server->serve_next_client(store));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  server->stop();
  server.reset();  // Waits for the thread, while the client is still connected.
}

// Waits for a client in one case and for a free place in the other.
void stop_ends_a_waiting_serve_next_client() {
  for (const bool full : {false, true}) {
    kv::Store store;
    kv::Server server(0, 1);
    std::optional<Client> client;
    if (full) {
      client.emplace(server);
      CHECK(server.serve_next_client(store));
    }
    std::thread thread([&] { CHECK(!server.serve_next_client(store)); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    server.stop();
    thread.join();
  }
}

}  // namespace

int main() {
  answers_ping_while_connected();
  answers_several_commands_sent_at_once();
  invalid_input_gets_an_error_and_a_disconnect();
  survives_a_client_that_leaves_early();
  a_port_in_use_is_an_error();
  a_restarted_server_can_use_the_same_port();
  serves_clients_at_the_same_time();
  a_client_over_the_limit_waits_for_a_place();
  destructor_waits_for_clients_to_leave();
  stop_disconnects_an_idle_client();
  stop_disconnects_a_client_that_does_not_read();
  stop_ends_a_waiting_serve_next_client();
  std::cout << "server_test: all checks passed\n";
}
