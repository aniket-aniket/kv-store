# kv-store

A key-value store written from scratch in C++17. The goal is a small database
that serves clients over the network, survives crashes and replicates to other
servers.

**Status:** early. The thread-safe in-memory store works, and a parser can
decode client commands that arrive in pieces, but the two are not connected yet.
Networking, persistence and replication are not built yet; see
[BACKLOG.md](BACKLOG.md).

## Build and test

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Add `-DKV_TSAN=ON` to the first command to check for data races with
ThreadSanitizer.

## Design so far

`kv::Store` is a hash map behind a reader-writer lock, so reads can run in
parallel while a write has exclusive access. Reads return a copy of the value,
so callers never hold a reference that another thread could change. The single
lock is the simplest correct choice; it will be measured before it is replaced.

`kv::parse_command` decodes a command in RESP, the Redis protocol. `GET name`
arrives as `*2\r\n$3\r\nGET\r\n$4\r\nname\r\n`: two strings, each sent
after its length. Because the length comes first, a value can contain any bytes,
even line endings.

`kv::CommandReader` handles input as a network delivers it: part of a command,
or several commands at once. It keeps unused bytes in a buffer and reports
whether it has a command, needs more bytes, or found invalid input. An
incomplete command is decoded again from its start when more bytes arrive, which
is simpler than remembering a position inside it.

One command may have at most 1024 arguments and take up at most 1 MiB. Without
limits, a client could announce a huge value and make the server store bytes
until it runs out of memory. Malformed input is reported at the first wrong
byte, without waiting for the rest of the line.
