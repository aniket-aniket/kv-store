// Runs the real server program and stops it with a signal, as Ctrl+C does.

#include <signal.h>

#include "check.h"
#include "client.h"
#include "server_process.h"

namespace {

void signal_stops_the_server(const char* program, int signal) {
  ServerProcess server(program);
  // Stays connected, so the server has to disconnect this client itself.
  Client client(server.port());
  client.send("*1\r\n$4\r\nPING\r\n");
  CHECK(client.receive(7) == "+PONG\r\n");

  server.stop(signal);
  CHECK(client.receive_all().empty());
}

}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 2);
  signal_stops_the_server(argv[1], SIGINT);
  signal_stops_the_server(argv[1], SIGTERM);
  std::cout << "shutdown_test: all checks passed\n";
}
