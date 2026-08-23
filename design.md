## Getting addresses
Have to call get addrinfo once to get the list of possible ipv4 and ipv6 addresses. loop through and connect to the first one that works (either ipv4 or ipv6 whichever is faster).

## Connecting to sockets
You must call getaddrinfo first, then socket, (between socket and bind i need to set ipv6 only off with setsockopt() to allow both ipv4 and ipv6 connections on one fd ) bind, listen, and then accept() until you get the number of sockets desired (the number of worker threads). then send out the worker threads to each deal with a different file descriptor. then you repeatedly recv().

## Thread Setup
i will need a "master" thread to make the socket system calls and then send off the file descriptors to worker threads for processing. I should wrap the master thread in a class to freeaddrinfo() upon the call of the destructor. the master thread should be wrapped in a class that runs through the socket(), bind(), and listen() functions in a member function for abstraction. the worker threads should be in a vector of functors (function objects) to where I can set the useful information such as the file descriptor before starting the thread.

## Job Queue
Each thread should continually push a class Job onto the jobs queue until the recv() call returns 0 (indicating closure of connection - should then indicate that in the http response as well). if the recv() call returns -1, then the worker thread should ask the master thread for another socket fd if there are any left to give.

## Error Handling
Error handling and failed system calls will need to be built into the thread classes (whatever i end up making them), errno for all system calls and gai_sterror for getaddrinfo



## Decisions Log
- 2026-08-08: Confirmed blocking thread pool (not epoll) for v1, per fall timeline. epoll is a v2 stretch goal only, post-applications. Will open up to half of the hardware concurrency threads for handling wrk connections (with one thread accepting connections) and will open the other half of the threads to handle the tasks