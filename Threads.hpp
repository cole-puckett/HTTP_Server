#ifndef THREADS_HPP
#define THREADS_HPP

#include <condition_variable>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <queue>
#include <mutex>
#include <atomic>

class Job {
private:
    int id_;
    
public:
    // define move constructor and other operations

};


class ConnectionQueue {
private:
    std::queue<int> fds;
    std::mutex fd_mutex;
    std::condition_variable fd_cv;
public:
    // ConnectionQueue();
    void push(int fd);
    int pop();
    // ~ConnectionQueue();
};


class JobQueue {
private:
    std::queue<Job> jobs;
    std::mutex job_mutex;
    std::condition_variable job_cv;
public:
    // JobQueue();
    void push(Job &&job);
    Job pop();
    // ~JobQueue();
};

const short max_length {300};

class http_handler {
private:
    int new_fd_ {};
    int recv_bytes_ {};
    char buffer[max_length];
public:
    void operator()(JobQueue &jobs, ConnectionQueue &connections, std::atomic<bool> &keep_running);
    void receive_loop(JobQueue &jobs);
};

// master thread that will handle the setup of sockets and then the delegation to worker threads
class masterThread {
private:
    struct addrinfo hints{};
    struct addrinfo *results {nullptr};
    int sock_fd_ {-1};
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
    bool setup_bind(struct addrinfo *ptr);
    bool setup_listen(int queue_size = 1024);
    int get_sockfd() {return sock_fd_; }
};

class task_handler {
public:
    void operator()(JobQueue &jobs);
};

#endif