# kv-store

A key-value store written from scratch in C++17. The goal is a small database
that serves clients over the network, survives crashes and replicates to other
servers.

**Status:** early. `./build/kv_server` listens on `127.0.0.1:6379` and answers
`PING`, `GET`, `SET` and `DEL`. To use another port, pass it as an argument. It
serves up to 100 clients at once, each on its
own thread. Ctrl+C disconnects them and stops it cleanly. Data is kept in memory
only and is lost when the server stops.
Persistence and replication are not built; see [BACKLOG.md](BACKLOG.md).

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

Replies are encoded by one small function per type: `+OK\r\n` for a status,
`-ERR ...\r\n` for an error, `:1\r\n` for an integer, `$3\r\nAda\r\n` for a
value and `$-1\r\n` for a missing value. Statuses and errors end at the first
line ending, so line endings inside them are replaced with spaces. Otherwise an
error that repeats a client's input could be read as two replies.

`kv::execute` joins these parts: it runs one decoded command against the store
and returns the encoded reply. It knows nothing about sockets, so it can be
tested without a network. A wrong command gets an error reply and changes
nothing. `DEL` can remove several keys, but one at a time, so another client may
briefly see only some of them gone.

`kv::Server` puts this on the network. For each client it repeats three steps:
receive some bytes, run every command they complete, send each reply. TCP
delivers a stream of bytes with no message boundaries, which is why
`CommandReader` has to find where each command ends. After invalid input it
sends an error and disconnects, because it cannot tell where the next command
starts. It accepts connections from the same machine only, as there are no
passwords or encryption.

Each client gets its own thread, so one that is idle or slow does not hold up
the others. All threads share one `kv::Store`, whose lock keeps them from
corrupting it. Threads cost memory and each connection needs an open file, so
the server stops accepting clients at 100; later ones wait in the operating
system's queue until someone leaves. The server keeps a set of its connected
clients, and its destructor waits for that set to become empty, so no thread can
use the server or the store after they are gone.

Ctrl+C sends the program SIGINT. By default that ends it at once, wherever its
threads happen to be. Instead, one thread waits for the signal and calls
`Server::stop`, which shuts down every client's socket. Threads that were
waiting for their client wake up and finish, and then `main` returns normally. A
command that is running finishes, but its reply may not arrive, as with any lost
connection. SIGTERM, which `kill` sends, does the same.
