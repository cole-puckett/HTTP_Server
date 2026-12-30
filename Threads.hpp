#ifndef THREADS_HPP
#define THREADS_HPP

#include <condition_variable>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <queue>
#include <unordered_map>
#include <string_view>
#include <mutex>
#include <atomic>
#include <optional>

enum class JobStatus {PENDING, FINISHED, INVALID};

class Job {
private:
    int id_;
    int fibonacci_;
    inline static std::atomic<int> next_id_ {};
    JobStatus status_;
    int result_;

public:
    // define move constructor and other operations
    Job() = delete;
    Job(int fibonacci) : id_{next_id_.fetch_add(1)}, fibonacci_{fibonacci},
    status_{JobStatus::PENDING}, result_{-1} {}     // construct with given fibonacci number

    Job(Job && rhs) = default;
    Job(const Job & rhs) = delete;
    Job & operator=(Job && rhs) = default;
    int get_id() const { return id_; }
    int get_fib() const { return fibonacci_; }
    JobStatus get_status() const { return status_; }
    int get_result() const { return result_; }
    void finish(int res) {result_ = res; status_ = JobStatus::FINISHED; }
};

struct JobInfo {
    int id;
    int fib;
    JobStatus status;
    int result;

    JobInfo & operator=(const Job& rhs);    // copy assignment from a Job
    explicit JobInfo(const Job& rhs);                // copy construction from a Job
    explicit JobInfo(JobStatus error) : id{-1}, fib{-1}, status{error}, result{-1} {}      // error value constructor for an invalid job ID
};

struct TaskItem {
    int id;
    int fib;
};

class JobMap {
private:
    std::unordered_map<int, Job> map;
    std::mutex map_mutex;
public:
    void push(Job&& job);
    JobInfo find(int id);
    void update(int id, int result);
};


class ConnectionQueue {
private:
    std::queue<int> fds;
    std::mutex fd_mutex;
    std::condition_variable fd_cv;
public:
    ConnectionQueue() = default;
    ConnectionQueue(const ConnectionQueue& other) = delete;
    ConnectionQueue(ConnectionQueue&& other) = delete;
    ConnectionQueue & operator=(const ConnectionQueue& other) = delete;
    ConnectionQueue & operator=(ConnectionQueue&& other) = delete;
    ~ConnectionQueue();
    
    void push(int fd);
    int pop(std::atomic<bool>& keep_running);
    void shutdown();
};


class JobQueue {
private:
    std::queue<TaskItem> jobs;
    std::mutex job_mutex;
    std::condition_variable job_cv;
public:
    // JobQueue();
    void push(TaskItem task);
    std::optional<TaskItem> pop(std::atomic<bool>& keep_running);  // move semantics / copy elision
    void shutdown();
    // ~JobQueue();
};

enum class HttpMethod {GET, POST, INVALID};

class http_handler {
private:
    static constexpr short max_length_ {1024};
    int new_fd_ {};
    int recv_bytes_ {};
    char buffer[max_length_] {};
    int content_length_ {};
    int body_start_ {};
    HttpMethod method_ {HttpMethod::INVALID};

    bool header_read();     // are all the headers of the request read?
    bool get_length_and_method();
    bool get_all_bytes();   // read into the buffer and set the first character of the body of the request
    int parse_fibonacci();    // return fibonacci number from a POST request
    int parse_id();        // parse the id from a GET request
    bool send_all(std::string_view response);        // send() wrapper to remedy partial send()'s
    void respond_and_close(std::string_view response);      // for sending error responses and closing the socket / handling cleanup
    void reset_buffer();    // reset character buffer and per-request class data members
    void clear();           // clear/reset HTTP request-related variables, helps upon error returns and getting a new fd

public:
    void operator()(JobQueue &jobs, ConnectionQueue &connections, JobMap& job_map, std::atomic<bool> &keep_running);
    void receive_loop(JobQueue &jobs, JobMap& job_map, std::atomic<bool>& keep_running);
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
    bool set_socket_options();
    bool setup_bind(struct addrinfo *ptr);
    bool setup_listen(int queue_size = 1024);
    int get_sockfd() {return sock_fd_; }
};

class task_handler {
public:
    void operator()(JobQueue &jobs, JobMap& job_map, std::atomic<bool>& keep_running);

private:
    int calculate_fibonacci(int fib);
};

#endif