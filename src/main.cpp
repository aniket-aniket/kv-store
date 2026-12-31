#include <signal.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <thread>

#include "kv/server.h"
#include "kv/store.h"

// Usage: kv_server [port]. Port 0 lets the operating system pick a free one.
int main(int argc, char** argv) {
  std::uint16_t port = 6379;  // The usual port for Redis.
  if (argc > 1) {
    char* end = nullptr;
    const long number = std::strtol(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || number < 0 || number > 65535) {
      std::cerr << "usage: kv_server [port]\n";
      return 1;
    }
    port = static_cast<std::uint16_t>(number);
  }

  // Blocked signals wait until sigwait() takes them, instead of ending the
  // program. Threads inherit this, so block them before starting any.
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGINT);   // Ctrl+C
  sigaddset(&signals, SIGTERM);  // kill
  pthread_sigmask(SIG_BLOCK, &signals, nullptr);

  int exit_code = 0;
  try {
    kv::Store store;
    kv::Server server(port);
    std::cout << "Listening on 127.0.0.1:" << server.port() << std::endl;

    std::thread stopper([&] {
      int signal = 0;
      sigwait(&signals, &signal);
      server.stop();
    });
    try {
      while (server.serve_next_client(store)) {
      }
    } catch (const std::exception& error) {
      std::cerr << "kv_server: " << error.what() << "\n";
      exit_code = 1;
      kill(getpid(), SIGTERM);  // Stop the same way as after Ctrl+C.
    }
    stopper.join();
  } catch (const std::exception& error) {
    std::cerr << "kv_server: " << error.what() << "\n";
    return 1;
  }
  std::cout << "Stopped" << std::endl;
  return exit_code;
}
