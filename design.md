## Getting addresses

Have to call get addrinfo once to get the list of possible ipv4 and ipv6 addresses. loop through and connect to the first one that works (either ipv4 or ipv6 whichever is faster).

## Connecting to sockets

You must call getaddrinfo first, then socket, (between socket and bind i need to set ipv6 only off with setsockopt() to allow both ipv4 and ipv6 connections on one fd ) bind, listen, and then accept() until you get the number of sockets desired (the number of worker threads). then send out the worker threads to each deal with a different file descriptor. then you repeatedly recv().

## Thread Setup

i will need a "master" thread to make the socket system calls and then send off the file descriptors to worker threads for processing. I should wrap the master thread in a class to freeaddrinfo() upon the call of the destructor. the master thread should be wrapped in a class that runs through the socket(), bind(), and listen() functions in a member function for abstraction. the worker threads should be in a vector of functors (function objects) to where I can set the useful information such as the file descriptor before starting the thread.

## Job Queue

Http_handler threads should continually push a class Job onto the jobs queue until the recv() call returns 0 (indicating closure of connection - should then indicate that in the http response as well). if the recv() call returns -1, then the worker thread should ask the master thread for another socket fd if there are any left to give.

## Error Handling

Error handling and failed system calls will need to be built into the thread classes (whatever i end up making them), errno for all system calls and gai_sterror for getaddrinfo

## Decisions Log

- 2026-08-08: Confirmed blocking thread pool (not epoll) for v1, per fall timeline. lock-free ring buffer (io_uring) is a v2 goal. Will open up to half of the hardware concurrency threads for handling wrk connections (with one thread accepting connections) and will open the other half of the threads to handle the tasks   
- 2026-08-09: Fixed thread split for the life of the process. HTTP handlers are never repurposed into task workers (not even after wrk finishes), because they must stay up to answer the Python script's status polling. Process runs until SIGINT.   
- 2026-08-09: Shutdown via `sigaction(SIGINT)`. The handler only sets a `std::atomic<bool>`; threads see the flag, leave their loops, wake condition variables, close sockets, and join, so destructors run in normal C++ context (not in the handler).   
- 2026-08-09: Long-lived HTTP workers pull fds from a shared mutex-protected ConnectionQueue instead of spawning a thread per connection.
- 2026-08-09: Keep masterThread / http_handler / task_handler in a single Threads.hpp/Threads.cpp pair until it grows enough to justify splitting.   
- 2026-08-09: getaddrinfo failure throws at the call site (message includes gai_strerror); main stays thin.   
- 2026-08-22: Logging: success milestones to stdout, errors to stderr, no separate log file in v1. Later, gate success prints behind a debug flag; errors stay unconditional. No per-request/per-job prints in the final build.   
- 2026-08-23: listen() backlog = 1024 (single accept thread needs the headroom). macOS clamps it to kern.ipc.somaxconn (default 128), so run `sudo sysctl -w kern.ipc.somaxconn=1024` before benchmarking; it resets on reboot.   
- 2026-08-23: sock_fd_ initialized to -1; addrinfo results initialized to nullptr and only freed if non-null.   
- 2026-08-30: Queues are owned by main and passed to thread functors via std::ref as operator() parameters (not stored as members). Notify the condition variable after releasing the lock.   
- 2026-10-21: Server assigns job IDs (static std::atomic counter in Job); clients never supply IDs. The ID is returned in the POST response body.   
- 2026-10-21: Job is move-only (copy deleted). JobQueue::pop() returns Job by value; push takes Job&&.   
- 2026-10-21: API shape: `POST /jobs` with JSON body `{"n": N}` and a correct Content-Length -> `201 {"id": X}`. `GET /jobs/<id>` -> `200 {"id", "status", "result"}`.   
- 2026-10-21: parse() takes no arguments and reads the member buffer/recv_bytes_ directly (no copy into std::string). recv loop appends at buffer + bytes_already_read; stop when headers (\r\n\r\n) plus Content-Length body bytes have arrived, not when the buffer isn't full.   
- 2026-10-21: wrk is for load numbers (RPS, p50/p99); a separate Python script measures end-to-end job completion by POSTing then polling GET.   
- 2026-10-26: Status GETs are answered directly by http_handler threads reading JobMap. Task workers only write status/result into the map; no second queue routes GET requests to them.
- 2026-10-26: use memcmp to compare each header line with "Content-Length:" until it is found, then use the content length to ensure enough bytes have been read within recv()
- 2026-10-28: Set socket timeout options so that a thread will not be stuck on a recv() call after shutdown has been initiated by the user with Ctrl + C. Close file descriptors with incorrect HTTP request formatting or timeouts, log errors to avoid
- 2026-10-28: Relying on move semantics to return a job from pop() method, noexcept on the move constructor and a deleted copy constructor.
- 2026-10-28: `SO_RCVTIMEO` in seconds (not ms) so handlers wake for shutdown and idle wrk keep-alives aren't dropped. On timeout `EAGAINEWOULDBLOCK`), peer close `recv` 0), or real `recv` error: `close` the fd (no leaks), then pop the next from ConnectionQueue. Buffer full with no `\r\n\r\n` → error response and close.
- 2026-10-28: Header end is the 4-byte sequence `"\r\n\r\n"`. Scan the full accumulated buffer (or back up a few bytes) so a terminator split across `recv`s isn't missed. Enough bytes after `\r` but not `\n` → `400` and close; not enough bytes yet → need more data, not an error.
- 2026-10-28: curl for testing, simple command that reuses same TCP socket:  
curl -X POST http://localhost:8080 -d "hello" --next -X POST http://localhost:8080 -d "goodbye"
- 2026-11-15: static std::atomic Job class member for assigning id's uses thread-safe fetch_add(1) for constructing Jobs. Job's stay move-only just for consistency and it being idiomatic, no real performance benefit with only two int's to track
- 2026-11-15: just filter the number from the request body for v1, v2 may include real JSON parsing. we can expect uniform requests
- 2026-11-15: individual helper methods send() the error response and close() the fd before returning an error response so that the main receive_loop() and get_all_bytes() can typically just return to get another fd from the queue
- 2026-11-15: parse the method and Content-length in one method, both added as class data members because they are owned by the class. Also helps avoid passing both between every helper method
- 2026-11-15: fib_ (fibonacci) data member taken out of http_handler class, that data is to be parsed and used to construct a Job, not data owned by the request handler class
- 2026-11-20: per-request variables are placed into the http_handler class and reset after every request to avoid passing between all helper functions
- 2026-11-20: HTTP method specified by HttpMethod enum
- 2026-11-22: reset_buffer() method to reset per-request variables upon the closing of a socket
- 2026-12-06: GET request responses include id, status, n, and result. Helps to verify calculations and server functionality