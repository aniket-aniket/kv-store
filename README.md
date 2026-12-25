# kv-store

A key-value store written from scratch in C++17. The goal is a small database
that serves clients over the network, survives crashes and replicates to other
servers.

**Status:** early. The thread-safe in-memory store works, and a parser can
decode one complete client command, but the two are not connected yet.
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
even line endings. For now the input must be exactly one complete command.
