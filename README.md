# ThreadVault - Concurrent File-Backed Key-Value Server

ThreadVault is a systems programming project written in C. It implements a small TCP key-value server backed by an append-only write-ahead log. The server uses POSIX threads, a bounded job queue, mutexes, condition variables, reader-writer locks, socket I/O, and file-system persistence.

The project is designed to demonstrate undergraduate computer systems concepts such as processes, threads, synchronization, interprocess communication, system calls, file I/O, and network programming.

## Why this project is systems-focused

ThreadVault connects multiple course topics in one compact project:

- TCP sockets for client/server communication.
- POSIX threads for concurrent request processing.
- Mutexes and condition variables for a bounded connection queue.
- Reader-writer locks for safe concurrent access to shared state.
- File descriptors and system calls for networking and persistence.
- Append-only log replay for crash-tolerant state reconstruction.
- A text protocol that can be tested manually with the included client or `nc`.

Unlike a shell or FUSE filesystem, this project focuses on concurrent server design and durable systems programming.

## Repository structure

```text
ThreadVault/
├── Makefile
├── README.md
├── include/
│   └── threadvault.h
├── src/
│   ├── client.c
│   ├── job_queue.c
│   ├── server.c
│   └── store.c
└── tests/
    └── smoke_test.sh
```

## Build

```bash
make
```

This creates:

```text
threadvault-server
threadvault-client
```

## Run the server

```bash
./threadvault-server 9090 data/threadvault.log 4
```

Arguments:

```text
./threadvault-server <port> <wal_path> <worker_threads>
```

Defaults are used if arguments are omitted:

```text
port = 9090
wal_path = data/threadvault.log
worker_threads = 4
```

## Run the client

Interactive mode:

```bash
./threadvault-client 127.0.0.1 9090
```

One-command mode:

```bash
./threadvault-client 127.0.0.1 9090 SET course systems
./threadvault-client 127.0.0.1 9090 GET course
./threadvault-client 127.0.0.1 9090 DEL course
```

You can also test with netcat:

```bash
printf "SET os threads\nGET os\nQUIT\n" | nc 127.0.0.1 9090
```

## Protocol

Each request is one line ending in `\n`.

```text
SET <key> <value>
GET <key>
DEL <key>
KEYS
STATS
QUIT
```

Responses:

```text
OK
VALUE <value>
NOT_FOUND
KEYS <k1> <k2> ...
STATS gets=<n> sets=<n> dels=<n> keys=<n>
ERR <reason>
BYE
```

## Persistence model

ThreadVault stores all mutations in an append-only write-ahead log:

```text
SET course systems
DEL course
```

When the server restarts, it replays the log to rebuild the in-memory hash table. Each committed mutation is flushed to disk to make the behavior visible and easy to reason about during systems testing.

## Testing

```bash
make test
```

The smoke test starts a server in the background, sends a sequence of client requests, checks output, and then stops the server.

## Concepts demonstrated

- `socket`, `bind`, `listen`, `accept`, `connect`, `read`, `write`, `close`
- Thread pools and worker lifecycle
- Bounded producer-consumer queue
- `pthread_mutex_t`, `pthread_cond_t`, and `pthread_rwlock_t`
- Concurrent access to shared memory
- Append-only log persistence and replay
- Text-based protocol design
- Error handling and graceful shutdown

## Resume-ready description

**ThreadVault - Concurrent File-Backed Key-Value Server**  
Built a C-based TCP key-value server using POSIX threads, socket programming, a bounded connection queue, and reader-writer locks for concurrent access. Added append-only log persistence with replay on startup, a CLI client, and smoke tests covering SET/GET/DEL/STATS workflows.
