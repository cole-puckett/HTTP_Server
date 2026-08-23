#include "Threads.hpp"
#include <cstdlib>
#include <cstring>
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

void http_handler::operator()(std::queue<int> &fds, std::mutex &fd_mutex, std::atomic<bool> &keep_running) {

}


http_handler::http_handler(){

}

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

void task_handler::operator()(){

}

task_handler::task_handler(){

}