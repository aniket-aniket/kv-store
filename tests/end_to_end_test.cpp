// Runs the real server program with several clients that are all connected and
// busy at the same time.

#include <signal.h>

#include <atomic>
#include <cstddef>
#include <deque>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "client.h"
#include "server_process.h"

namespace {

constexpr int kClients = 8;
constexpr int kRounds = 300;

// A deque, because a Client cannot be moved, which a vector would require.
using Clients = std::deque<Client>;

std::string bulk(const std::string& text) {
  return "$" + std::to_string(text.size()) + "\r\n" + text + "\r\n";
}

std::string command(const std::vector<std::string>& words) {
  std::string bytes = "*" + std::to_string(words.size()) + "\r\n";
  for (const std::string& word : words) bytes += bulk(word);
  return bytes;
}

std::string ask(Client& client, const std::vector<std::string>& words,
                std::size_t reply_size) {
  client.send(command(words));
  return client.receive(reply_size);
}

// Calls work(client, number) for every client at once, each on its own thread.
void run_together(Clients& clients,
                  const std::function<void(Client&, int)>& work) {
  std::vector<std::thread> threads;
  for (int i = 0; i < kClients; ++i) {
    threads.emplace_back([&, i] { work(clients[i], i); });
  }
  for (std::thread& thread : threads) thread.join();
}

// A mix-up between connections would give a client someone else's value.
void each_client_reads_its_own_writes(Clients& clients) {
  run_together(clients, [](Client& client, int number) {
    const std::string key = "client-" + std::to_string(number);
    for (int round = 0; round < kRounds; ++round) {
      const std::string value = key + "-round-" + std::to_string(round);
      CHECK(ask(client, {"SET", key, value}, 5) == "+OK\r\n");
      const std::string reply = bulk(value);
      CHECK(ask(client, {"GET", key}, reply.size()) == reply);
    }
  });
}

// Every client writes its own letter 10,000 times to the same key. A reader may
// see any client's value, but never a mixture of two.
void a_shared_value_is_never_mixed(Clients& clients) {
  run_together(clients, [](Client& client, int number) {
    const std::string mine(10000, static_cast<char>('a' + number));
    const std::size_t reply_size = bulk(mine).size();
    for (int round = 0; round < kRounds; ++round) {
      CHECK(ask(client, {"SET", "shared", mine}, 5) == "+OK\r\n");
      const std::string reply = ask(client, {"GET", "shared"}, reply_size);
      // The first letter follows "$10000\r\n". All the others must match it.
      CHECK(reply.size() == reply_size);
      CHECK(reply == bulk(std::string(10000, reply[8])));
    }
  });
}

// All clients try to delete the same keys. For each key, exactly one of them
// must be told that it did.
void each_key_is_deleted_once(Clients& clients) {
  const auto key = [](int round) { return "key-" + std::to_string(round); };
  for (int round = 0; round < kRounds; ++round) {
    CHECK(ask(clients[0], {"SET", key(round), "x"}, 5) == "+OK\r\n");
  }
  std::atomic<int> deleted{0};
  run_together(clients, [&](Client& client, int) {
    for (int round = 0; round < kRounds; ++round) {
      const std::string reply = ask(client, {"DEL", key(round)}, 4);
      CHECK(reply == ":0\r\n" || reply == ":1\r\n");
      if (reply == ":1\r\n") ++deleted;
    }
  });
  CHECK(deleted == kRounds);
}

}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 2);
  ServerProcess server(argv[1]);
  Clients clients;
  for (int i = 0; i < kClients; ++i) clients.emplace_back(server.port());

  each_client_reads_its_own_writes(clients);
  a_shared_value_is_never_mixed(clients);
  each_key_is_deleted_once(clients);
  server.stop(SIGTERM);
  std::cout << "end_to_end_test: all checks passed\n";
}
