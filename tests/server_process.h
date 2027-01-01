#pragma once

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>

#include "check.h"

// Runs the real server program as a separate process, on a free port.
class ServerProcess {
 public:
  explicit ServerProcess(const char* program) {
    int output[2];
    CHECK(pipe(output) == 0);
    pid_ = fork();
    CHECK(pid_ != -1);
    if (pid_ == 0) {
      // In the new process: send its output to the pipe and become the server.
      dup2(output[1], STDOUT_FILENO);
      close(output[0]);
      close(output[1]);
      // A failed CHECK ends the test without stopping the server. This makes
      // the operating system end it after 20 seconds, before ctest's limit of
      // 30, so that ctest reports the failed check and not a timeout.
      alarm(20);
      execl(program, program, "0", static_cast<char*>(nullptr));
      _exit(127);  // Only reached if execl() failed.
    }
    close(output[1]);

    // The server prints its port once it is ready for clients.
    output_ = fdopen(output[0], "r");
    int port = 0;
    CHECK(std::fscanf(output_, "Listening on 127.0.0.1:%d", &port) == 1);
    port_ = static_cast<std::uint16_t>(port);
  }

  ServerProcess(const ServerProcess&) = delete;
  ServerProcess& operator=(const ServerProcess&) = delete;

  std::uint16_t port() const { return port_; }

  // Sends the signal and checks that main() returns 0. That is not the case if
  // the server crashed, or if ThreadSanitizer found a data race in it. Call
  // this once, at the end of the test.
  void stop(int signal) {
    CHECK(kill(pid_, signal) == 0);
    int status = 0;
    CHECK(waitpid(pid_, &status, 0) == pid_);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    std::fclose(output_);
  }

 private:
  pid_t pid_ = -1;
  FILE* output_ = nullptr;
  std::uint16_t port_ = 0;
};
