#ifndef THREADS_HPP
#define THREADS_HPP

#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <queue>
#include <mutex>
#include <atomic>

class http_handler {
private:
    int new_fd_;
    int recv_bytes_;
public:
    void operator()(std::queue<int> &fds, std::mutex &fd_mutex, std::atomic<bool> &keep_running);
    http_handler();
};

// master thread that will handle the setup of sockets and then the delegation to worker threads
class masterThread {
private:
    struct addrinfo hints{};
    struct addrinfo *results;
    int sock_fd_;
public:
    masterThread();
    ~masterThread();
    masterThread & operator=(masterThread & rhs) = delete;
    masterThread & operator=(masterThread && rhs) = delete;
    masterThread(masterThread & other) = delete;
    void get_addrinfo();
    void setup();
    int accept_fd();
    bool setup_socket(struct addrinfo *ptr);
    bool set_socket_options(struct addrinfo *ptr);
    bool setup_bind(int sock_fd, struct addrinfo *ptr);
    bool setup_listen(int queue_size = 100);
    int get_sockfd() {return sock_fd_; }
};

class task_handler {
private:
    

public:
    void operator()();
    task_handler();
};

#endif