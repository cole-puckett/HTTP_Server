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
#include <vector>
#include <functional>
#include <cassert>
#include <csignal>
#include <pthread.h>

using std::println;

// use an atomic stop flag to know when to exit all threads
// will handle ctrl + c from the user to exit cleanly
std::atomic<bool> keep_running {true};
static_assert(std::atomic<bool>::is_always_lock_free);

extern "C" void handle_shutdown_signal([[maybe_unused]] int signum){
    keep_running.store(false, std::memory_order_relaxed);
}

sigset_t setup_shutdown_handler();

int main() {

    // sets up atomic boolean flag and sigaction shutdown
    // also masks SIGINT and SIGTERM signals in the threadpool threads (threads inherit the masked signals from where they are created)
    // returns the set of signals to unmask after spawning threads
    sigset_t mask = setup_shutdown_handler();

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


    // queues and mutexes
    ConnectionQueue connections;
    JobQueue jobs;

    // Hashmap for the jobs being worked, allows them to be looked up
    JobMap job_map;

    println("Launching Threads");

    for (int i{}; i < task_threadcount; ++i){
        task_threads.emplace_back(std::thread {task_handler{}, std::ref(jobs), std::ref(job_map), std::ref(keep_running)});
        current_task_threads++;
        println("Task thread #{} launched", current_task_threads);
    }
    

    for (int i{}; i < http_threadcount; ++i){
        http_threads.emplace_back(std::thread{http_handler{}, std::ref(jobs), std::ref(connections), std::ref(job_map), std::ref(keep_running)});
        current_http_threads++;
        println("HTTP thread #{} launched", current_http_threads);
    }

    // unblock SIGINT and SIGTERM from main thread, allows main thread to handle Ctrl + C
        // threadpool threads inherited the signal masking
    pthread_sigmask(SIG_UNBLOCK, &mask, nullptr);


    while (keep_running.load(std::memory_order_relaxed)) {
        int fd = master_thread.accept_fd();

        if (fd != -1){
            // lock mutex and push, also calls notify_one
            connections.push(fd);
        }

    }

    println();
    println();

    println("Exiting cleanly, termination caught");
    println("shutting down connection queue and job queue");
    
    connections.shutdown();
    jobs.shutdown();

    // join threads before exiting

    println("Joining threads");

    for (auto iter {http_threads.begin()}; iter < http_threads.end(); iter++) {
        iter->join();
    }


    for (auto iter {task_threads.begin()}; iter < task_threads.end(); iter++) {
        iter->join();
    }

    println("Exiting main cleanly");

    return 0;
}

sigset_t setup_shutdown_handler(){
    
    // block SIGINT and SIGTERM so that the worker threads don't receive signal from Ctrl + C
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &mask, nullptr);
    
    struct sigaction catch_shutdown {};

    catch_shutdown.sa_handler = handle_shutdown_signal;
    sigemptyset(&catch_shutdown.sa_mask);
    catch_shutdown.sa_flags = 0;

    sigaction(SIGINT, &catch_shutdown, nullptr);
    sigaction(SIGTERM, &catch_shutdown, nullptr);

    // use another sigaction call to ignore SIGPIPE signals
    // (caused by abrupt client disconnections and the resulting send() calls on a dead socket)
    struct sigaction ignore_sigpipe {};
    
    ignore_sigpipe.sa_handler = SIG_IGN;
    sigemptyset(&ignore_sigpipe.sa_mask);
    ignore_sigpipe.sa_flags = 0;

    sigaction(SIGPIPE, &ignore_sigpipe, nullptr);

    return mask;
}