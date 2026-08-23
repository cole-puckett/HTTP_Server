#include <atomic>
#include <cstddef>
#include <string>
#include <thread>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <print>
#include <cstring>
#include <unistd.h>
#include <sys/wait.h>
#include "Threads.hpp"
#include <vector>
#include <queue>
#include <functional>

using std::println;

int main() {
    masterThread master_thread;

    // gets address info
    master_thread.get_addrinfo();
    println("Successfully got address info");
    
    

    // handles socket(), setsockopt(), bind(), listen()
    master_thread.setup();
    short port {8080};
    println("Successfully setup socket, listening on port {}\n", port);


    const short thread_count = std::thread::hardware_concurrency();
    println("Hardware concurrency: {}", thread_count);
    const short task_threadcount = thread_count / 2;
    println("task worker threads: {}", task_threadcount);
    const short master_threadcount = 1;
    println("master thread: {}", master_threadcount);
    const short http_threadcount = thread_count - task_threadcount - master_threadcount;
    println("http handling threads: {}", http_threadcount);

    // threadpools

    std::vector<std::thread> http_threads;
    std::vector<std::thread> task_threads;

    // loop to accept a connection to pass onto an http_handler thread

    short current_http_threads {}, current_task_threads {};

    // we need to continually loop through and be looking to accept new connections
    // we must check if we need 
    // 1. a new thread
    // 2. if a thread needs a new file descriptor
    // 3. if the threads are all done

    // we can spawn in all our threads and pass in the file descriptor queue by reference
    // that way, we won't have to kill a thread and spawn a new one if the connection has an error in a thread. we can just pull the next one off the job queue, but we must use a mutex

    for (int i{}; i < task_threadcount; ++i){
        task_threads.emplace_back(std::thread {task_handler{}});
        current_task_threads++;
    }

    // connected file descriptors queue
    std::queue<int> connection_fds;
    std::mutex fd_mutex;
    
    std::atomic<bool> keep_running {true};

    for (int i{}; i < http_threadcount; ++i){
        http_threads.emplace_back(std::thread{http_handler{}, std::ref(connection_fds), std::ref(fd_mutex), std::ref(keep_running)});
        current_http_threads++;
    }


    while (keep_running) {
        int fd = master_thread.accept_fd();

        if (fd != -1){
            // lock mutex
            std::scoped_lock lock {fd_mutex};
            connection_fds.push(fd);
            // notify one
        }

    }


    // join threads before exiting

    for (auto iter {http_threads.begin()}; iter < http_threads.end(); iter++) {
        iter->join();
    }


    for (auto iter {task_threads.begin()}; iter < task_threads.end(); iter++) {
        iter->join();
    }

    return 0;

}