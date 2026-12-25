# Backlog

Tasks are done in order. Each one should be a small, tested change.

## Stage 1: serve clients over the network

The protocol is a subset of RESP, the Redis protocol, so `redis-cli` can be
used as a client.

- [x] Thread-safe in-memory store with get, set and delete
- [x] RESP parser: decode one complete command (array of bulk strings)
- [ ] RESP parser: handle input that arrives in pieces
- [ ] RESP parser: reject malformed input and enforce size limits
- [ ] RESP writer: encode strings, integers, errors and null
- [ ] Command layer: run PING, GET, SET and DEL against the store
- [ ] TCP server: accept one client on localhost and answer PING
- [ ] TCP server: serve many clients, one thread each
- [ ] Shut down cleanly on Ctrl+C
- [ ] End-to-end test: several clients over real sockets
- [ ] README: how to run the server and connect with `redis-cli`

## Stage 2: survive crashes

- [ ] Write-ahead log: record format with length and checksum
- [ ] Write-ahead log: append each write before confirming it
- [ ] Replay the log on startup
- [ ] Ignore a half-written record at the end of the log
- [ ] Choice of fsync policy: every write or once per second
- [ ] Snapshots, so the log can be shortened
- [ ] Crash test: kill the server mid-write and check no confirmed write is lost

## Stage 3: go faster, with measurements

- [ ] Benchmark tool: throughput and p50/p99 latency
- [ ] Record baseline results in docs/BENCHMARKS.md
- [ ] Split the store into shards with separate locks, and measure the change
- [ ] Replace one thread per client with an event loop, and measure the change
- [ ] Key expiry (EXPIRE and TTL)
- [ ] Memory limit with least-recently-used eviction

## Stage 4: replicate

- [ ] Design note: leader and follower replication, and what it guarantees
- [ ] Follower receives a full copy from the leader
- [ ] Follower receives new writes as they happen
- [ ] Follower reconnects and catches up after a disconnect
- [ ] Failure test: stop the leader and promote a follower
