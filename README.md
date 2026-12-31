# Multithreaded C++ HTTP/1.1 Server (v1.0)

A multithreaded HTTP/1.1 server and asynchronous job queue built from scratch in C++23 using raw POSIX sockets and the standard library — no networking or HTTP frameworks.

Every component – socket setup, TCP stream framing, HTTP parsing, thread pools, synchronization, and signal-driven shutdown – was hand-coded to build C++ systems depth and understand what happens beneath high-level web server frameworks.

> **AI Usage:** All C++ server code was written by hand with zero AI code generation. Cursor agents were constrained via [`AGENTS.md`](AGENTS.md) to syntax lookups, tradeoff discussions, and direction, and were only used to generate the external benchmarking scripts ([`poll_benchmark.py`](poll_benchmark.py) and [`wrk_post_requests.lua`](wrk_post_requests.lua)).

## Video Demo

*Prefer captions? Watch on [YouTube](https://www.youtube.com/watch?v=aT_LjaFPUmc)*

https://github.com/user-attachments/assets/6df1fa47-50f8-4c4b-a75b-0d57a7ed1297

## Overview

Upon starting the server, it launches threads allocated to different tasks (see below) and listens for incoming socket connections and HTTP requests. When an HTTP POST request submits a number `n`, the server:

1. parses the request
2. constructs a `Job`
3. moves it into the `JobMap` to make it available for lookup
4. queues the task for background worker threads
5. returns the ID assigned to that `Job`.

Then, the server calculates the Fibonacci sequence value for the given integer `n` and updates the `JobMap` "result" and "status" fields for that `Job`.

Incoming HTTP GET requests to `http://localhost:8080/jobs/<id>` (with `id` being the returned `Job` ID in the original POST request) return the current information related to that `Job`.

## Architecture

```text
                         ┌─────────────────────┐
TCP clients ───────────► │ accept loop         │
                         │ POSIX listening fd  │
                         └──────────┬──────────┘
                                    │ accepted fds
                         ┌──────────▼──────────┐
                         │ ConnectionQueue     │
                         │ mutex + condvar     │
                         └──────────┬──────────┘
                                    │
                         ┌──────────▼──────────┐
                         │ HTTP handler pool   │
                         │ recv / parse / send │
                         └──────┬────────┬─────┘
                                │ POST   │ GET
                         ┌──────▼───┐  ┌─▼────────┐
                         │ JobQueue │  │ JobMap   │
                         └────┬─────┘  └────▲─────┘
                              │             │
                         ┌────▼─────────────┴──┐
                         │ task worker pool    │
                         │ compute + update    │
                         └─────────────────────┘

```

The server splits `std::thread::hardware_concurrency()` across three roles: one main thread dedicated to `accept()`, an HTTP handler pool dedicated to network I/O and parsing, and a task worker pool dedicated to CPU compute. On an 8-core machine, this allocates 1 accept thread, 4 HTTP handlers, and 3 task workers.

## Key Implementation Details

### Why Separate Network I/O and Compute Thread Pools?

Separating the HTTP handler pool from the task worker pool prevents CPU-bound work from starving network responsiveness:

* **Prevents I/O starvation:** HTTP handlers only perform lightweight work: reading sockets, parsing headers, returning `201 Created`, and serving `GET` status lookups from `JobMap`. Offloading computation ensures slow jobs cannot peg handler threads at 100% CPU and stall incoming connections or status polls.
* **Isolates request latency:** Clients receive an immediate acknowledgment as soon as a job is enqueued, keeping HTTP throughput and tail latency independent of compute duration.
* **Matches concurrency to workload:** Compute workers are bounded to avoid context-switching and cache thrashing, while blocking I/O handlers are allocated around connection concurrency.
* **Explicit backpressure:** Placing `JobQueue` between the two pools absorbs traffic bursts cleanly in memory while the HTTP request side stays responsive.

### Socket Handling

* **Dual-stack networking:** Single IPv6 listening socket with `IPV6_V6ONLY` disabled, accepting both IPv4 and IPv6 clients on one file descriptor.
* **Explicit TCP stream framing:** Accumulates bytes into a fixed 1024-byte stack buffer per handler, detects `\r\n\r\n` across partial `recv()` syscalls, parses `Content-Length`, and performs in-place scanning and buffer shifting for pipelined/coalesced requests with `memcmp` and `memmove` to leverage vectorized implementations and avoid string allocations.

### Safe Multithreading and Thread Synchronization

* **Bounded concurrency & synchronization:** Coordinates multithreaded data handoffs via dual mutex + condition variable queues (`ConnectionQueue`, `JobQueue`) and a mutex-guarded `JobMap`. Stateful callable handlers (`operator()`) keep per-thread buffers encapsulated on the stack without heap allocations.
* **Single-owner job concurrency & safe snapshots:** `Job` objects are move-only with lock-free atomic ID generation (`std::atomic<int>::fetch_add()`) and live exclusively inside `JobMap` (inserted as `PENDING` before returning `201 Created` to eliminate read-after-write races). `JobMap::find()` returns a `JobInfo` value snapshot constructed under the lock so callers never hold references across lock release, while `JobQueue` carries lightweight `TaskItem` descriptors to the compute pool.
* **Sanitizer verified:** Tested under both AddressSanitizer/UBSan (`-fsanitize=address,undefined`) and ThreadSanitizer (`-fsanitize=thread`) under concurrent load and mid-load shutdown.

### Error Handling and Reliability

* **Reliable writes & socket tuning:** Custom `send_all()` loop handles partial `send()` calls and `EINTR`; accepted sockets enable `TCP_NODELAY` and a 1-second `SO_RCVTIMEO` to reclaim handler threads from stalled or slow-body clients.
* **Strict input & bounds validation:** Rejects malformed request paths, unsupported HTTP methods (`405 Method Not Allowed`), and signed integer overflows (`n > 46` and `Content-Length` overflow guards) before enqueueing work.
* **Graceful signal shutdown & RAII:** Masks `SIGINT` and `SIGTERM` before spawning worker threads (and ignores `SIGPIPE`) so only the main thread catches shutdown signals via `sigaction`, flips a lock-free `std::atomic<bool>`, unblocks waiting workers with mutex-synchronized `notify_all()`, exits workers cleanly without magic sentinels via `std::optional<TaskItem>` (`std::nullopt`), joins all threads, and cleans up sockets and queued file descriptors via RAII (`masterThread`, `~ConnectionQueue()`).

### Allocation and Overhead Consciousness

* **Low-overhead C++23 utilities:** Uses `constexpr std::string_view` for static error responses (zero allocations and compile-time lengths), `std::string::reserve()` + `.append()` to reduce response reallocations, and scoped `enum class` states (`HttpMethod`, `JobStatus`).

## API

Clients submit a Fibonacci index `n` (`0 <= n <= 46`, bounded by signed 32-bit `int` limits) and poll for completion.

### Submit a Job

```http
POST /jobs HTTP/1.1
Content-Type: application/json
Content-Length: 9

{"n": 42}

```

Response (`201 Created`):

```json
{"id": 7}

```

### Poll Job Status

```http
GET /jobs/7 HTTP/1.1

```

Response (`200 OK`):

```json
{"id": 7, "n": 42, "status": "finished", "result": 267914296}

```

Invalid IDs return `404 Not Found`; malformed requests, invalid paths, or `n > 46` return `400 Bad Request`; unsupported methods return `405 Method Not Allowed`.

## Build and Run

### Requirements

* POSIX-compatible OS (macOS / Linux)
* C++23 compiler with `<print>` support
* CMake 3.20+

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/app

```

On macOS, raise the kernel listen backlog before load testing (resets on reboot):

```bash
sudo sysctl -w kern.ipc.somaxconn=1024

```

Quick `curl` test:

```bash
curl -i -X POST http://localhost:8080/jobs \
  -H 'Content-Type: application/json' \
  -d '{"n": 20}'

curl -i http://localhost:8080/jobs/0

```

## Benchmarks

**Test environment:** Apple M3 (8 cores, 16 GB RAM, macOS), Apple Clang `-O3` (`Release`), `kern.ipc.somaxconn=1024`, 4 HTTP handler threads / 3 task worker threads. Server restarted between runs.

### 1. HTTP Ingestion Throughput (`wrk`, 30s runs)

Command: `wrk -t<T> -c<C> -d30s --latency -s wrk_post_requests.lua http://127.0.0.1:8080`

> *Benchmarks target 127.0.0.1 directly to pin traffic to the leaner IPv4 loopback path rather than localhost's default IPv6 (::1) resolution on macOS.*

| Connections (`-t` / `-c`) | Throughput (Requests/sec) | p50 Latency | p99 Latency | Notes                                      |
| ------------------------- | ------------------------- | ----------- | ----------- | ------------------------------------------ |
| `-t1 -c1`                 | `58,343.00`               | `15.00us`   | `19.00us`   | 1/4 HTTP handlers active                   |
| `-t2 -c2`                 | `102,191.76`              | `17.00us`   | `27.00us`   | 2/4 HTTP handlers active                   |
| `-t3 -c3`                 | `134,773.82`              | `18.00us`   | `45.00us`   | 3/4 HTTP handlers active                   |
| `-t2 -c4`                 | `148,312.34`              | `21.00us`   | `54.00us`   | Peak scaling ceiling (4/4 handlers pinned) |
| `-t2 -c10`                | `141,109.42`              | `21.00us`   | `47.00us`   | Blocking I/O wall: 6 connections queued    |
| `-t2 -c50`                | `141,878.96`              | `21.00us`   | `48.00us`   | Blocking I/O wall: 46 connections queued   |

- *Note on* `wrk` *thread counts:* Thread counts (`-t`) are chosen to divide `-c` evenly (since `wrk` allocates connections per thread via integer division) while keeping client-side CPU contention low on localhost.
- *Note on* `wrk` *timeouts:* Connections beyond 4 sit queued in `ConnectionQueue` behind pinned keep-alive handlers. Since `wrk` does not log timeouts on sockets that never receive a byte, starvation is shown by the Python poller below.

### 2. End-to-End Job Completion (`poll_benchmark.py`, 500 jobs)

| Scenario                  | Completed / Attempted | Timeouts | p50 Latency | p99 Latency | Avg Polls/Job |
| ------------------------- | --------------------- | -------- | ----------- | ----------- | ------------- |
| Unloaded (baseline)       | `500 / 500`           | `0`      | `0.091 ms`  | `0.188 ms`  | `1.00`        |
| Under `wrk -t3 -c3` load  | `500 / 500`           | `0`      | `0.107 ms`  | `0.242 ms`  | `1.00`        |
| Saturated (`wrk -t4 -c4`) | `0 / 5`               | `5`      | `—`         | `—`         | `—`           |

> *All results are the median of 3 runs (30s each for* `wrk`*) against 127.0.0.1 with Wi-Fi off and power connected*
<p></p>

![HTTP Server Latency Benchmarks](docs/benchmarks.png)

## Design Decisions & Known v1 Limitations

* **Blocking I/O with persistent connections (intentional v1 baseline):** Keeping a fixed blocking pool makes queues, backpressure, and thread pinning explicit and measurable. The obvious tradeoff is that `N` keep-alive connections starve client # `N+1` — this is the exact bottleneck v2 is designed to eliminate.
* **Global mutex contention:** All HTTP handlers and task workers contend on single mutexes for `JobMap` and `JobQueue`. Under heavy `wrk` load, lock contention and `std::unordered_map` rehashing dominate tail latency.
* **Hot-path allocations & unbounded map growth:** Response strings are built with `std::string` per request and completed jobs remain in `JobMap` until process exit (fine for finite benchmark runs, unsafe for long-lived production traffic without TTL/ring-buffer eviction).
* **Timed** `accept()` **for shutdown:** Sets a 3-second `SO_RCVTIMEO` on the listening socket to close the check-then-block `EINTR` signal shutdown race without adding a per-connection `poll()` syscall. This relies on macOS/Linux behavior rather than strict POSIX portability.
* **Simplified v1 request parsing:** Assumes uniform `POST /jobs` payloads of the form `{"n": N}` and extracts the numeric field directly rather than implementing full route validation and a general JSON parser.

Additional architecture notes are recorded in [`design.md`](design.md).

## v2 Roadmap

* Replace blocking sockets with an event-driven Linux `io_uring` / `epoll` architecture
* Replace mutex-guarded queues and maps with a lock-free ring buffer and sharded/bounded job storage
* Eliminate hot-path `std::string` heap allocations using fixed stack buffers
* Add strict route validation, full JSON parsing, and containerized Linux benchmarking (`perf` / Docker)