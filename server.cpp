#include <cstddef>
#include <string>
#include <thread>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <print>
#include <iostream>
#include <cstring>
#include <unistd.h>
#include <errno.h>
#include <sys/wait.h>
#include <cstdio>
#include "classes.hpp"


int main() {
    masterThread master_thread;

    // gets address info
    master_thread.get_addrinfo();

    int thread_count = std::thread::hardware_concurrency();
    if (thread_count == 0){
        thread_count = 4;
    }

    // handles socket(), setsockopt(), bind(), listen()
    master_thread.setup();

    // accepts a connection to pass onto a worker thread
    master_thread.get_fd();

    std::vector<std::thread> threadpool (thread_count);





}