# HTTP Server

A multithreaded HTTP/1.1 server and asynchronous job system built from scratch in modern C++.

I am writing the networking, request parsing, connection handling, thread coordination, and job-processing infrastructure myself using only the C++ standard library and raw POSIX sockets. There is no Boost.Asio, HTTP framework, thread-pool library, or JSON library hiding the systems work. The goal is not merely to serve a response—it is to understand and be able to defend every layer between an incoming TCP connection and a completed job.

> **Project status:** active development. The TCP listener, bounded request buffer, HTTP request framing, persistent-connection loop, connection queue, job queue, and `POST` response path are implemented. Job execution, thread-safe status lookup, graceful shutdown, and complete `GET /jobs/<id>` responses are still in progress.

## What this project demonstrates

- **Raw socket programming:** `getaddrinfo`, `socket`, `setsockopt`, `bind`, `listen`, `accept`, `recv`, and `send`
- **Dual-stack networking:** one IPv6 listening socket configured to accept both IPv6 and IPv4-mapped connections
- **Concurrent architecture:** a dedicated accept loop feeding a fixed pool of HTTP handlers through a mutex-protected connection queue
- **Producer/consumer coordination:** condition variables wake waiting HTTP and task workers without busy-waiting
- **Stream-aware HTTP parsing:** requests are assembled across partial `recv()` calls, framed with `\r\n\r\n` and `Content-Length`, and preserved when multiple requests arrive in one read
- **Persistent connections:** HTTP handlers process multiple requests on the same socket until the peer closes or an error occurs
- **Resource ownership:** socket and address-info cleanup are tied to object lifetime, with invalid descriptor states represented explicitly
- **Modern C++:** C++23, RAII, move-only job objects, deleted copy operations, scoped locking, atomics, function objects, and standard containers
- **Performance-conscious choices:** fixed-size request buffers, in-place parsing with `memcmp`, buffer compaction with `memmove`, reserved response storage, `TCP_NODELAY`, and a configurable listen backlog

## Architecture

```text
                         ┌─────────────────────┐
TCP clients ───────────► │ accept loop         │
                         │ POSIX listening fd  │
                         └──────────┬──────────┘
                                    │ accepted fds
                                    ▼
                         ┌─────────────────────┐
                         │ ConnectionQueue     │
                         │ mutex + condvar     │
                         └──────────┬──────────┘
                                    │
                         ┌──────────▼──────────┐
                         │ HTTP handler pool   │
                         │ recv / parse / send │
                         └──────┬────────┬─────┘
                                │ POST   │ GET
                                ▼        ▼
                         ┌──────────┐  ┌──────────┐
                         │ JobQueue │  │ JobMap   │
                         └────┬─────┘  └────▲─────┘
                              │             │
                         ┌────▼─────────────┴─┐
                         │ task worker pool   │
                         │ compute + update   │
                         └────────────────────┘
```

The process divides the machine's reported hardware concurrency between HTTP handlers and task workers, while reserving the main thread for accepting connections. HTTP handlers remain dedicated to network work; task workers remain dedicated to computation. This fixed split keeps responsibilities clear and prevents slow jobs from directly blocking socket handling.

## Request lifecycle

The finished API is designed around asynchronous Fibonacci jobs:

1. A client submits a number with `POST /jobs`.
2. The server assigns the job an ID and returns `201 Created`.
3. A task worker removes the job from the queue and computes it.
4. The client polls `GET /jobs/<id>` for the job's status and result.

Planned response shapes:

```http
POST /jobs
{"n": 42}

HTTP/1.1 201 Created
{"id": 7}
```

```http
GET /jobs/7

HTTP/1.1 200 OK
{"id": 7, "status": "finished", "n": 42, "result": 267914296}
```

The application protocol is deliberately small so the project can focus on transport behavior, concurrency, ownership, synchronization, and measurement rather than third-party integrations.

## Build and run

### Requirements

- A POSIX-compatible system
- A C++23 compiler with `<print>` support
- CMake 3.20 or newer

```bash
cmake -S . -B build
cmake --build build
./build/app
```

The server listens on port `8080`.

To send a request to the currently implemented `POST` path:

```bash
curl -i -X POST http://localhost:8080/jobs \
  -H 'Content-Type: application/json' \
  -d '{"n": 20}'
```

## Benchmarking

The repository includes `wrk_post_requests.lua` for generating randomized POST traffic:

```bash
wrk -t4 -c128 -d30s -s wrk_post_requests.lua http://localhost:8080
```

The final benchmark suite will report throughput and latency percentiles such as p50 and p99. A separate client will measure full job-completion latency by submitting jobs and polling their status; this keeps HTTP throughput distinct from computation time.

No performance numbers are published yet because the end-to-end job path is not complete. Results will be added only after the behavior under test is correct and reproducible.

## Design choices

### Blocking I/O with a fixed thread pool

Version 1 intentionally uses blocking sockets and long-lived workers instead of one thread per connection or an event loop. This provides bounded thread creation and makes queueing, synchronization, and backpressure visible. An `epoll`/`io_uring` design is a possible later comparison, not an abstraction used to skip the fundamentals.

### Explicit request buffering

TCP is a byte stream, so one `recv()` is not assumed to equal one HTTP request. Each handler tracks accumulated bytes, finds the header terminator, parses `Content-Length`, waits for the complete body, and moves any pipelined bytes to the front of the buffer for the next iteration.

### Move-only jobs

Jobs receive IDs from an atomic counter and cannot be copied. Queue operations transfer ownership with move semantics, making the handoff between request handlers and task workers explicit.

### One listener for IPv4 and IPv6

The server creates an IPv6 socket and disables `IPV6_V6ONLY`, allowing a single listener and accept path to handle both address families.

## Roadmap

- Complete the synchronized job map and status responses
- Execute queued Fibonacci jobs in the task-worker pool
- Install signal-driven graceful shutdown and wake blocked workers
- Add a reliable `send_all` path for partial writes
- Add automated correctness and concurrency tests
- Benchmark throughput, p50 latency, and p99 latency with `wrk`
- Package and deploy the server in a container

Detailed implementation decisions are recorded in [`design.md`](design.md), and current work is tracked in [`backlog.md`](backlog.md).

## Why I built it this way

This is a learning and portfolio project, but the constraint is practical: every line should be something I can explain from the operating-system boundary upward. Building directly on POSIX and the standard library forced me to reason about short reads, request boundaries, descriptor lifetime, lock ownership, wake-up conditions, move semantics, and how work moves through a concurrent system—the details that higher-level server frameworks intentionally hide.
