#include <atomic>
#include <cstddef>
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
#include <unordered_map>
#include <vector>
#include <functional>

// TODO: handle receiving loop (parse http requests) for http_handlers and push real jobs onto the queue
// TODO: handle GET requests and make the JobMap thread-safe for http_handlers to read and job_handlers to write
// then, handle job handling

using std::println;

int main() {
    masterThread master_thread;

    // gets address info
    master_thread.get_addrinfo();
    println("Successfully got address info");

    // handles socket(), setsockopt(), bind(), listen()
    master_thread.setup();
    short port {8080};
    println("Successfully setup socket, listening on port {}:\n", port);

    short temp_thread_count = std::thread::hardware_concurrency();

    if (temp_thread_count == 0){
        temp_thread_count = 8;
    }

    const short thread_count = temp_thread_count; 



    println("Hardware concurrency: {}", thread_count);
    const short task_threadcount = thread_count / 2;
    println("task worker threads: {}", task_threadcount);
    const short master_threadcount = 1;
    println("master thread: {}", master_threadcount);
    const short http_threadcount = thread_count - task_threadcount - master_threadcount;
    println("http handling threads: {}", http_threadcount);

    // threadpools

    std::vector<std::thread> http_threads;
    http_threads.reserve(http_threadcount);
    std::vector<std::thread> task_threads;
    task_threads.reserve(task_threadcount);

    // loop to accept a connection to pass onto an http_handler thread

    short current_http_threads {}, current_task_threads {};

    // use an atomic stop flag to know when to exit all threads
    // will handle ctrl + c from the user to exit cleanly

    // queues and mutexes
    ConnectionQueue connections;
    JobQueue jobs;

    // stop signal atomic variable
    std::atomic<bool> keep_running {true};

    // Hashmap for the jobs being worked, allows them to be looked up
    std::unordered_map<int, std::string> JobMap;

    println("Launching Threads");

    for (int i{}; i < task_threadcount; ++i){
        task_threads.emplace_back(std::thread {task_handler{}, std::ref(jobs), std::ref(keep_running), std::ref(JobMap)});
        current_task_threads++;
    }
    

    for (int i{}; i < http_threadcount; ++i){
        http_threads.emplace_back(std::thread{http_handler{}, std::ref(jobs), std::ref(connections), std::ref(keep_running)});
        current_http_threads++;
    }


    while (keep_running) {
        int fd = master_thread.accept_fd();

        if (fd != -1){
            // lock mutex and push, also calls notify_one
            connections.push(fd);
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