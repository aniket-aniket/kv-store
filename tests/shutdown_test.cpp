// Runs the real server program and stops it with a signal, as Ctrl+C does.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>

#include "check.h"

namespace {

void signal_stops_the_server(const char* program, int signal) {
  int output[2];
  CHECK(pipe(output) == 0);
  const pid_t server = fork();
  CHECK(server != -1);
  if (server == 0) {
    // In the new process: send its output to the pipe and become the server.
    dup2(output[1], STDOUT_FILENO);
    close(output[0]);
    close(output[1]);
    execl(program, program, "0", static_cast<char*>(nullptr));
    _exit(127);  // Only reached if execl() failed.
  }
  close(output[1]);

  // The server prints its port once it is ready for clients.
  FILE* lines = fdopen(output[0], "r");
  int port = 0;
  CHECK(std::fscanf(lines, "Listening on 127.0.0.1:%d", &port) == 1);

  // Stay connected, so the server has to disconnect this client itself.
  const int client = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(static_cast<std::uint16_t>(port));
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  CHECK(connect(client, reinterpret_cast<const sockaddr*>(&address),
                sizeof(address)) == 0);
  CHECK(send(client, "*1\r\n$4\r\nPING\r\n", 14, 0) == 14);
  char reply[7];
  CHECK(recv(client, reply, sizeof(reply), MSG_WAITALL) == 7);

  CHECK(kill(server, signal) == 0);
  int status = 0;
  CHECK(waitpid(server, &status, 0) == server);
  // False if the signal ended the program instead of main() returning.
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  CHECK(recv(client, reply, sizeof(reply), 0) == 0);

  close(client);
  std::fclose(lines);
}

}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 2);
  signal_stops_the_server(argv[1], SIGINT);
  signal_stops_the_server(argv[1], SIGTERM);
  std::cout << "shutdown_test: all checks passed\n";
}
