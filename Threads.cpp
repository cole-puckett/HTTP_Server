#include "Threads.hpp"
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <netdb.h>
#include <cerrno>
#include <stdexcept>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <cerrno>
#include <print>
#include <unistd.h>

masterThread::masterThread() {
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
}

masterThread::~masterThread(){
    if (results != nullptr) {
        freeaddrinfo(results);
    }
}

void masterThread::get_addrinfo(){
    if (int status; (status = getaddrinfo(NULL, "8080", &hints, &results)) != 0) {
        std::string error_msg = "Failed to get address information: ";
        throw std::runtime_error(error_msg + gai_strerror(status));
    }
    
}

void masterThread::setup(){
    for (struct addrinfo *ptr {results}; ptr != nullptr; ptr = ptr->ai_next) {
        
        if (setup_socket(ptr)) {

            if (set_socket_options(ptr)){
                
                if (setup_bind(ptr)){
                    
                    if (setup_listen(1024)){
                        return;
                    }
                }
            }
        }
    }

    throw std::runtime_error("Could not setup socket connection");
    return;
}

bool masterThread::setup_socket(struct addrinfo *ptr) {
    sock_fd_ = socket(ptr->ai_family, ptr->ai_socktype, ptr->ai_protocol);
    if (sock_fd_ == -1){
        std::println(stderr, "Socket failed to connect: {}", static_cast<std::string>(std::strerror(errno)));
        return false;
    }
    return true;
}

bool masterThread::set_socket_options(struct addrinfo *ptr){
    int off {};
    if (setsockopt(sock_fd_, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off)) != -1) {
        return true;
    }
    
    std::println(stderr, "Set socket options failed: {}", static_cast<std::string>(std::strerror(errno)));
    close(sock_fd_);
    return false;
}

bool masterThread::setup_bind(struct addrinfo *ptr){
    if (bind(sock_fd_, ptr->ai_addr, ptr->ai_addrlen) != -1) {
        return true;
    }

    std::println(stderr, "Socket bind failed: {}", static_cast<std::string>(std::strerror(errno)));
    close(sock_fd_);
    return false;
}

bool masterThread::setup_listen(int queue_size){
    if (listen(sock_fd_, queue_size) != -1) {
        return true;
    }

    std::println(stderr, "Failed to listen: {}", static_cast<std::string>(std::strerror(errno)));
    close(sock_fd_);
    return false;
}


int masterThread::accept_fd(){
    struct sockaddr other_sockaddr;
    socklen_t size = sizeof(other_sockaddr);
    int new_fd = accept(sock_fd_, &other_sockaddr, &size);

    if (new_fd != -1) {
        return new_fd;
    }

    std::println(stderr, "Failed to accept: {}", static_cast<std::string>(std::strerror(errno)));
    return -1;
}


void http_handler::operator()(JobQueue &jobs, ConnectionQueue &connections, std::atomic<bool> &keep_running) {
    while (keep_running) {
        new_fd_ = connections.pop();
        receive_loop(jobs);
    }

}

void http_handler::receive_loop(JobQueue &jobs) {
    recv_bytes_ = recv(new_fd_, buffer, max_length, 0);

    // parse http request

    // respond

    Job job;
    // push job onto jobs queue
    jobs.push(std::move(job));
}


void task_handler::operator()(JobQueue &jobs){
    Job job = jobs.pop();

    // push job id and status onto jobMap

    // work job

    // update status to finished
}

void ConnectionQueue::push(int fd){
    {
        std::scoped_lock<std::mutex> lock {fd_mutex};
        fds.push(fd);
    }
    fd_cv.notify_one(); 
}

int ConnectionQueue::pop() {
    std::unique_lock<std::mutex> lock {fd_mutex};
    fd_cv.wait(lock, [&](){ return !fds.empty(); });
    int fd = fds.front();
    fds.pop();
    lock.unlock();
    return fd;
}

void JobQueue::push(Job &&job) {
    std::scoped_lock lock {job_mutex};
    jobs.push(std::move(job));
}

Job JobQueue::pop(){
    std::unique_lock lock {job_mutex};
    job_cv.wait(lock, [&]() { return !jobs.empty(); });
    Job job = std::move(jobs.front());
    jobs.pop();
    lock.unlock();
    return job;
}