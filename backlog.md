# Backlog / Next Steps

This file is to keep track of the things I need to implement next

Open work only. Settled design decisions live in design.md

## http_handler — receive / parse (current focus)

### main

- [x] set default thread values if hardware_concurrency returns 0

### GitHub

- [ ] which changes do i commit, i haven't made commits in a long time and i feel as though i've implemented too much

### get_all_bytes

- [x] Check `recv()` return value on every call (0 = peer closed, -1 = error/timeout via errno)
- [x] On close/error/timeout: close fd, leave loop, return to `operator()` to re-check `keep_running` / pop next fd
- [x] Accumulate with `recv_bytes_`; stop when headers (`\r\n\r\n`) **and** body (`Content-Length`) are fully in the buffer
- [x] Wire `end_header` from where `\r\n\r\n` was found; return index of first byte after headers
- [x] Finish the post-header `recv` loop (update `recv_bytes_`, respect buffer capacity)
- [x] Handle “wanted N bytes but got fewer/more than expected” (partial `recv`, buffer limits)
- [x] check recv() on looping through request body
- [x] reset_buffer() with memmove() and ensure to run read_header() before calling recv() again
- [x] find a way to return or store content length for finding where to reset the buffer (where the first request ends and the next begins)
- [x] set socket timeout options to not get stuck in a recv() call after user shutdown
- [x] fix header_read before the while loop, we can't have it return false from a bad request format and close the socket and then try to recv() on it
- [x] make sure that the content length isn't too long for our buffer

### get_length_and_method

- [x] advance when the character is 'C' but not the beginning of "Content-Length:"
- [x] handle parsing a request with no "Content-Length:" and close the socket

### header_read

- [x] Scan for full 4-byte `"\r\n\r\n"` across the accumulated buffer (don’t false-negative on a terminator split across `recv`s)
- [x] Enough bytes after `\r` but not `\n` → bad request, close fd; not enough bytes yet → need more data, not an error
- [x] Buffer full with no `\r\n\r\n` → error response, then close
- [ ] return upon GET method, GET requests have no content-length

### get_content_length

- [x] Finish search when `"Content-Length:"` is not at the start of the buffer (walk header lines with `memcmp`)
- [x] Decide how to handle missing/invalid Content-Length (try/catch around `std::stoi` or validate digits first)

### parse / receive_loop

- [x] Distinguish GET vs POST; pull `n` from POST body / job id from GET path
- [ ] reset all request-related variables upon getting a new file descriptor from the queue
- [ ] POST path: parse → assign job → respond `201 {"id": X}` → push Job → mark pending in JobMap
- [ ] GET path: parse job id → lookup JobMap → respond `200 {"id","status","result"}` (no push to JobQueue)
- [x] Keep-alive: loop on same fd until connection closed, then pop next fd
- [ ] Finish incomplete `send(...)` / Job construction / `jobs.push` in `receive_loop`

### Socket / shutdown plumbing (tied to recv loop)

- [x] Set `SO_RCVTIMEO` so handlers aren’t stuck in `recv` after Ctrl+C (`keep_running` false)
- [x] Log `recv`/format errors with `strerror`; always close fds you’re done with

## task_handler

- [ ] Write job id + pending status into JobMap when work starts
- [ ] Compute fibonacci for the job
- [ ] Update JobMap to finished (with result)