#include <cstdint>
#include <exception>
#include <iostream>

#include "kv/server.h"
#include "kv/store.h"

int main() {
  constexpr std::uint16_t kPort = 6379;  // The usual port for Redis.
  try {
    kv::Store store;
    kv::Server server(kPort);
    std::cout << "Listening on 127.0.0.1:" << server.port() << std::endl;
    while (true) server.serve_next_client(store);
  } catch (const std::exception& error) {
    std::cerr << "kv_server: " << error.what() << "\n";
    return 1;
  }
}
