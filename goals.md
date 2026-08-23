# HTTP Server — Project Goals & Design Decisions

## Purpose
Portfolio-defining systems project. Primary artifact for internship applications targeting quant dev, systems/infra engineering, and AI infrastructure roles. This is also my CS50x final project.

Every line of code in this repo must be something I can explain and defend in an interview. This project exists to build genuine understanding of sockets, concurrency, and C++ systems programming, not to produce a working server as fast as possible.

## What This Project Is
A multi-threaded HTTP server written in C++ using raw POSIX sockets and a custom thread pool. No external networking or HTTP libraries (no Boost.Asio, no cpp-httplib, etc). The whole point is building the primitives myself. It will be wrapped with a job queue - the wrk requests will send a number, and the http handling threads will push a job with an id onto the job queue. then, the task worker threads will complete the job and push the status and result into a hashmap of Job objects. currently, the "job" is going to be calculating fibonacci numbers. I will use a python script to submit job post requests and then repeatedly check on its status ("pending" or "done") with get requests to measure the speed at which random jobs are completed

## Non-Negotiable Constraints
- No external networking/HTTP frameworks or libraries.
- No AI-generated code I can't explain line by line. AI assistance is for clarifying concepts, syntax, and debugging after I've made a genuine attempt, not for writing implementation.
- Prefer being told what to think about over being told the answer. Don't skip ahead to solutions.

## Settled Design Decisions
- **Sockets:** IPv6 sockets with `IPV6_V6ONLY` disabled, so the server works over both IPv6 and IPv4 without managing two separate address families/listeners.
- **Concurrency model:** Thread pool (not one-thread-per-request spawned ad hoc, and not purely event-driven/async for v1).
- **Language/tooling:** C++, CMake + Ninja build, targeting Apple Clang/clangd locally.

## Open Decisions (do not assume an answer)

## Build Philosophy
Reading (A Tour of C++) builds the mental model. This project is scoped to require concepts I couldn't have implemented correctly before that reading, roughly: RAII socket wrapper, single-threaded walking skeleton, HTTP parsing, thread pool, hardening/benchmarking, deployment. The project should stress-test the reading, not restate it.

## Definition of Done (v1)
A deployed, working multi-threaded HTTP server at a live URL that I can walk through design-decision by design-decision in an interview, including tradeoffs I considered and rejected. I also want it to be benchmarked by wrk so i can have numbers showcasing the low-latency system i was able to build.