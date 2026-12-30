#include "Threads.hpp"
#include <atomic>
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
#include <netinet/tcp.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <cerrno>
#include <print>
#include <unistd.h>
#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <optional>

namespace errors {
    constexpr std::string_view not_found {"HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\nConnection: keep-alive\r\nContent-Length: 25\r\n\r\n{\"error\": \"ID not found\"}"};
    constexpr std::string_view bad_request_format {"HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"};
    constexpr std::string_view unallowed_method {"HTTP/1.1 405 Method Not Allowed\r\nAllow: GET, POST\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"};
} // namespace errors

masterThread::masterThread() {
    hints.ai_family = AF_INET6;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
}

masterThread::~masterThread(){
    if (results != nullptr) {
        freeaddrinfo(results);
    }

    if (sock_fd_ != -1){
        close(sock_fd_);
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
        
        if (setup_socket(ptr) && set_socket_options() && setup_bind(ptr) && setup_listen(1024)){
            return;
        }
    }

    throw std::runtime_error("Could not setup socket connection");
}

bool masterThread::setup_socket(struct addrinfo *ptr) {
    sock_fd_ = socket(ptr->ai_family, ptr->ai_socktype, ptr->ai_protocol);
    if (sock_fd_ == -1){
        std::println(stderr, "Socket failed to connect: {}", static_cast<std::string>(std::strerror(errno)));
        return false;
    }
    return true;
}

bool masterThread::set_socket_options(){
    int off {};
    int yes {1};

    auto fail_and_cleanup = [&]() {
        std::println(stderr, "Set socket options failed: {}", static_cast<std::string>(std::strerror(errno)));
        close(sock_fd_);
        sock_fd_ = -1;
        return false;
    };

    if (setsockopt(sock_fd_, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off)) == -1) {
        return fail_and_cleanup();
    } else if (setsockopt(sock_fd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1) {
        return fail_and_cleanup();
    }
    
    return true;
}

bool masterThread::setup_bind(struct addrinfo *ptr){
    if (bind(sock_fd_, ptr->ai_addr, ptr->ai_addrlen) != -1) {
        return true;
    }

    std::println(stderr, "Socket bind failed: {}", static_cast<std::string>(std::strerror(errno)));
    close(sock_fd_);
    sock_fd_ = -1;
    return false;
}

bool masterThread::setup_listen(int queue_size){
    
    struct timeval tv;
    tv.tv_sec = 3;
    tv.tv_usec = 0;
    
    if (listen(sock_fd_, queue_size) != -1) {
        if (setsockopt(sock_fd_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != -1){
            return true;
        }        
    }
    
    std::println(stderr, "Failed to listen: {}", static_cast<std::string>(std::strerror(errno)));
    close(sock_fd_);
    sock_fd_ = -1;
    return false;
}


int masterThread::accept_fd(){
    
    int new_fd = accept(sock_fd_, nullptr, nullptr);

    struct timeval tv;
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    
    int flag = 1;

    auto fail_and_cleanup = [&]() {
        std::println(stderr, "Failed to set socket options: {}", static_cast<std::string>(std::strerror(errno)));
        close(new_fd);
        return -1;
    };

    
    if (new_fd == -1) {
        
        // if it is a regular timeout or the signal for shutdown
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR){
            return -1;
        }

        std::println(stderr, "Failed to accept: {}", static_cast<std::string>(std::strerror(errno)));
        return -1;
    } else if (setsockopt(new_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == -1) {
        return fail_and_cleanup();
    } else if (setsockopt(new_fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag)) == -1) {
        return fail_and_cleanup();
    }

    return new_fd;
}


void http_handler::operator()(JobQueue& jobs, ConnectionQueue& connections, JobMap& job_map, std::atomic<bool> &keep_running) {
    
    // TODO:
        // successfully parse GET vs POST and pull the number 'n' out of the requests
        // handle reading more or less than the amount we wanted in the buffer

    while (keep_running.load(std::memory_order_relaxed)){
        new_fd_ = connections.pop(keep_running);

        if (new_fd_ == -1){
            return;     // shutdown signal, connections.pop() returned -1
        }

        receive_loop(jobs, job_map,keep_running);
        clear();    // will clear/reset class HTTP request-related variables upon error or connection close
    }
}

void http_handler::receive_loop(JobQueue &jobs, JobMap& job_map, std::atomic<bool>& keep_running){
    
    // POST requests - either from wrk or Python, no need to separate how they're handled
        // 1. parse the request
        // 2. find fibonacci number for the job
        // 3. build and send response
        // 4. push job onto the job queue and write pending into the job map

    // GET requests - from Python, checking a job's status after it has been submitted
        // 1. parse request for job ID
        // 2. lookup job ID in JobMap
        // 3. build response and send it back

    // will only exit loop upon error forcing us to return or the atomic shutdown flag

    /* Steps:
        1. read all the headers
        2. find content length and request type (GET vs POST)
        3. send a response
        4. either create a job or perform a lookup in the jobs map
        5. repeat until forced to go back
    */

    while (keep_running.load(std::memory_order_relaxed)){
    
        // will set body_start_ to be the first byte after the headers / first byte of the request body
        
        if (!get_all_bytes()){
            // problem with header, recv() calls, connection closed, or another error
            return;     // go get another fd from the queue
        }
        
        
        if (method_ == HttpMethod::GET){
            int lookup_id = parse_id();
            
            if (lookup_id == -1){   // bad GET request url formatting
                return;
            }

            // perform lookup in JobMap
            const JobInfo job = job_map.find(lookup_id);

            if (job.status == JobStatus::PENDING){
                // result is stil pending
                std::string response {"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "};
                response.reserve(response.size() + 50);   // arbitrary number big enough to fit the rest of the response without more allocations

                // create response body
                std::string body = "{\"id\": " + std::to_string(job.id) + ", \"n\": " + 
                std::to_string(job.fib) + ", \"status\": \"pending\", \"result\": 0}";

                // .append() is faster than concatentation and requires no new object allocations
                // better to .append() twice rather than prepend the content-length to the body with +
                response.append(std::to_string(body.size()) + "\r\n\r\n");
                response.append(body);

                if (!send_all(response)){
                    return;
                }
            
            } else if (job.status == JobStatus::FINISHED){    // job is finished
                std::string response {"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "};
                response.reserve(response.size() + 50);   // arbitrary number big enough to fit the rest of the response without more allocations

                std::string body = "{\"id\": " + std::to_string(job.id) + ", \"n\": " + std::to_string(job.fib) + 
                ", \"status\": \"finished\", \"result\": " + std::to_string(job.result) + "}";

                response.append(std::to_string(body.size()) + "\r\n\r\n");
                response.append(body);

                if (!send_all(response)){
                    return;
                }

            } else {
                // JobStatus is INVALID, ID not found
                if (!send_all(errors::not_found)){
                    return;
                }
            }
            
        } else if (method_ == HttpMethod::POST){
            int fib = parse_fibonacci();       // parse fibonacci number into a temporary value incase of error, instead of constructing Job directly with parse_number()
            
            if (fib == -1){
                return;
            }
            
            Job job {fib};   // construct job with fibonacci number
            int id {job.get_id()};     // grab assigned id
            
            job_map.push(std::move(job));   // push it onto the job map before responding object created so it does exist

            jobs.push(TaskItem{id, fib});      // push the task onto the job queue with copy elision of a temporary item

            std::string msg {"HTTP/1.1 201 Created\r\nContent-Type: application/json\r\nConnection: keep-alive\r\nContent-Length: "};
            msg.reserve(msg.size() + 25);   // arbitrary number big enough to fit the rest of the response without more allocations
            
            std::string body = "{\"id\": " + std::to_string(id) + '}';     // build response body
            
            msg.append(std::to_string(body.size()) + "\r\n\r\n");
            msg.append(body);     // append to the response

            if (!send_all(msg)){
                return;
            }
            
        }

        reset_buffer();     // move all extra buffer bytes read in to the front

    }
}

bool http_handler::get_all_bytes(){

    // going to keep track of current bytes with recv_bytes_
    // going to read until we have read all the headers, indicated by \r\n\r\n
    // we will parse each header line with memcmp for "Content-Length:" (memcmp is optimized with SIMD and unsafe compared to strncmp)
    // then, we will use recv_bytes_ >= body_start + content_length to ensure enough bytes are read from recv()

    bool read_header {false};

    // we have to read before calling recv() because the bytes could already be leftover in the buffer
    read_header = header_read();

    // if the headers did exist but the formatting was wrong, we have to return without ever calling recv()
    if (new_fd_ == -1){
        // bad http formatting request, file descriptor has been closed
        // return to get a new fd from the queue
        return false;
    }
    
    // main loop
    // read until we have read all of the headers
    while (!read_header){
        int new_bytes = recv(new_fd_, (buffer + recv_bytes_), max_length_ - recv_bytes_, 0);
        
        if (new_bytes <= 0){
            // connection closed or error or timeout, return and get a new fd
            close(new_fd_);
            new_fd_ = -1;
            return false;
        }
        
        recv_bytes_ += new_bytes;
        read_header = header_read();
        
        if (new_fd_ == -1){
            // bad http formatting request, file descriptor has been closed
            // return to get a new fd from the queue
            return false;
        }
    }

    // header has been read, must parse for content_length and GET or POST request
    if (!get_length_and_method()){  // method will close socket upon failure, we just have to return
        return false;
    }

    while (recv_bytes_ < body_start_ + content_length_){
        int new_bytes = recv(new_fd_, (buffer + recv_bytes_), max_length_ - recv_bytes_, 0);
        
        if (new_bytes <= 0){
            // connection closed or error or timeout, return and get a new fd
            close(new_fd_);
            new_fd_ = -1;
            return false;
        }

        recv_bytes_ += new_bytes;
    }

    return true;
}

bool http_handler::header_read(){


    
    // we must check the number of bytes read by recv to ensure the connection is not
        // closed or that there is no error returned
        // log errors with strerror and ensure to close all fds that we aren't going
        // to use anymore
    
    constexpr std::string_view header_end = "\r\n";

    for (int i{}; i < recv_bytes_ - 3; ++i){    // - 3 to make sure there's enough space in the buffer for \r\n\r\n
        if (buffer[i] == '\r'){
            if (buffer[i + 1] != '\n'){
                // bad request format, \r was not followed by \n
                respond_and_close(errors::bad_request_format);

                return false;

            } else {
                if (memcmp((buffer + i + 2), header_end.data(), header_end.size()) == 0){
                    body_start_ = i + 4;
                    return true;
                }
            }
        }
    }

    if (recv_bytes_ == max_length_){
        respond_and_close(errors::bad_request_format);        
    }

    return false;
}

bool http_handler::get_length_and_method(){

    constexpr std::string_view post = "POST";
    constexpr std::string_view get = "GET";

    bool get_request = memcmp(buffer, get.data(), get.size()) == 0;
    bool post_request = memcmp(buffer, post.data(), post.size()) == 0;

    if (get_request){
        method_ = HttpMethod::GET;
        content_length_ = 0;
        return true;
    } else if (post_request){
        method_ = HttpMethod::POST;
    } else {
        method_ = HttpMethod::INVALID;
        respond_and_close(errors::unallowed_method);
        return false;
    }

    bool found {false};
    constexpr std::string_view header = "Content-Length:";
    int header_size = header.size();
    int i {};

    for (; i < body_start_ - header_size; ++i){
        if (buffer[i] == 'C'){
            
            found = memcmp((buffer + i), header.data(), header_size) == 0;

            if (found) {
                break;
            }

        }
    }

    content_length_ = 0;

    if (found){
        
        i += header_size;    // jump past "Content-Length:"
        
        while (buffer[i] == ' '){
            i++;    // skip any whitespace
        }

        while (buffer[i] >= '0' && buffer[i] <= '9'){   // while it's a numeric character
            content_length_ = content_length_ * 10 + (buffer[i] - '0');
            i++;

            if (content_length_ + body_start_ > max_length_){
                respond_and_close(errors::bad_request_format);
                return false;
            }

        }

        // ensure the content_length in request is not huge and would go past our buffer limits
        if (body_start_ + content_length_ > max_length_){
            respond_and_close(errors::bad_request_format);
            return false;
        }    

        return true;

    } else {
        respond_and_close(errors::bad_request_format);
        return false;
    }

}

int http_handler::parse_fibonacci(){
    
    // Example:
    // content-length: 4
    // body_start: index 4
    // bytes: (header) 0123 4567 (content)
    // would loop 4,5,6,7 (from 4 to < 8)
    // true amount of bytes in the buffer is 8, so body_start + content_length should =< recv_bytes_

    int fib = 0;
    bool numeric {false};

    for (int i{body_start_}; i < body_start_ + content_length_; ++i){
        
        if (buffer[i] >= '0' && buffer[i] <= '9'){
            fib = fib * 10 + (buffer[i] - '0');
            numeric = true;
        }

        if (fib > 46){
            respond_and_close(errors::bad_request_format);
            return -1;
        }
        
    }
    
    if (fib == 0 && !numeric){      // "numeric" flag allows the user to submit {"n": 0}
        respond_and_close(errors::bad_request_format);
        return -1;
    }

    return fib;
}

int http_handler::parse_id(){
    
    // buffer + 4 should be the beginning of /jobs/
    // GET /jobs/(id)
    // 01234

    constexpr std::string_view target = "/jobs/";
    bool correct_format = (memcmp((buffer + 4), target.data(), target.size()) == 0);

    if (!correct_format){
        respond_and_close(errors::bad_request_format);
        return -1;
    }

    int i {10};     // first character after /jobs/
    // GET /jobs/(id)
    // 0123456789

    unsigned int id {};

    // if the first character isn't a number
    if ( !(buffer[i] >= '0' && buffer[i] <= '9')){
        respond_and_close(errors::bad_request_format);
        return -1;
    }

    for (; buffer[i] >= '0' && buffer[i] <= '9'; ++i){
        id = id * 10 + (buffer[i] - '0');
    }

    // if the character after the id is not a space (bad formatting)
    // or if the index is past 19 (over 9 digits of an ID, clearly incorrect and risks integer overflow soon after)
    // if the server creates over 999 million jobs then i'll have to update to a long int
    if (buffer[i] != ' ' || i > 18){
        respond_and_close(errors::bad_request_format);
        return -1;
    }

    return id;

}

bool http_handler::send_all(std::string_view response){
    
    int length = response.size();
    int total_sent {}, sent {};

    while (total_sent < length){
        sent = send(new_fd_, (response.data() + total_sent), response.size() - total_sent, 0);

        if (sent == -1){
            
            if (errno != EINTR){
                close(new_fd_);
                return false;
            }

        } else {
            total_sent += sent;
        }
    }

    return true;

}

void http_handler::respond_and_close(std::string_view response){
    
    if (send_all(response)){
        close(new_fd_);
    }

    new_fd_ = -1;
}

void http_handler::reset_buffer(){
    
    // reset the buffer to move the bytes read past our 1st request to the front of the buffer
    // will also reset associated variables to be ready for the next request

    int used_bytes = body_start_ + content_length_;
    int leftover = recv_bytes_ - used_bytes;

    memmove(buffer, (buffer + used_bytes), leftover);

    method_ = HttpMethod::INVALID;
    content_length_ = 0;
    body_start_ = 0;
    recv_bytes_ = leftover;
}

void http_handler::clear(){
    
    if (new_fd_ != -1){
        close(new_fd_);
    }
    
    new_fd_ = -1;
    recv_bytes_ = 0;
    content_length_ = 0;
    body_start_ = 0;
    method_ = HttpMethod::INVALID;
}

void task_handler::operator()(JobQueue &jobs, JobMap& job_map, std::atomic<bool>& keep_running){
    
    // no need to worry about waiting for a job to come in or acquiring a lock, JobQueue abstracts it away

    // utilizes move semantics / copy elision
    // will evalute to false if std::nullopt is returned by pop()
    while (auto task = jobs.pop(keep_running)){
    
        // work job
        int result = calculate_fibonacci(task->fib);
    
        // update status to finished
        job_map.update(task->id, result);    // update the job map with the result
    }
}

int task_handler::calculate_fibonacci(int fib){
    
    // fib(0) = 0, fib(1) = 1, fib(2) = 1, fib(3) = 2, fib(4) = 3, fib(5) = 5, etc

    if (fib == 0){
        return 0;
    } else if (fib == 1){
        return 1;
    }

    int previous {1};
    int second_prev {};
    int result {};

    // iterative because recursion is slow
    for (int i{1}; i < fib; ++i){
        result = previous + second_prev;
        second_prev = previous;
        previous = result;
    }
    
    return result;
}

void ConnectionQueue::push(int fd){
    {
        std::scoped_lock<std::mutex> lock {fd_mutex};
        fds.push(fd);
    }
    fd_cv.notify_one(); 
}

int ConnectionQueue::pop(std::atomic<bool>& keep_running) {
    
    std::unique_lock<std::mutex> lock {fd_mutex};
    fd_cv.wait(lock, [&]() {
        return !fds.empty() || !keep_running.load(std::memory_order_relaxed);
    });

    // return -1 if shutdown has been signaled
    if (!keep_running.load(std::memory_order_relaxed)){
        return -1;
    }

    int fd = fds.front();
    fds.pop();
    lock.unlock();
    return fd;
}

void ConnectionQueue::shutdown(){
    
    // acquire mutex to ensure no workers have it
    // if a worker was in the middle of going to sleep while the stop flag was changing,
    //  a plain notify_all() would miss it

    {
        std::scoped_lock<std::mutex> lock {fd_mutex};
    }
    fd_cv.notify_all();
}

ConnectionQueue::~ConnectionQueue(){

    while (!fds.empty()){
        int temp_fd = fds.front();
        close(temp_fd);
        fds.pop();
    }
}

void JobQueue::push(TaskItem task) {
    {
        std::scoped_lock lock {job_mutex};
        jobs.push(std::move(task));
    }
    job_cv.notify_one();
}

std::optional<TaskItem> JobQueue::pop(std::atomic<bool>& keep_running){    // relies on move semantics / copy elision
    std::unique_lock lock {job_mutex};
    job_cv.wait(lock, [&]() {
        return !jobs.empty() || !keep_running.load(std::memory_order_relaxed);
    });

    // return nullopt if it is time for shutdown
    if (!keep_running.load(std::memory_order_relaxed)){
        return std::nullopt;
    }
    
    std::optional<TaskItem> task = std::move(jobs.front());
    jobs.pop();
    lock.unlock();
    return task;
}


void JobQueue::shutdown(){
    
    // acquire mutex to ensure no workers have it
    // if a worker was in the middle of going to sleep while the stop flag was changing,
    //  a plain notify_all() would miss it
    
    {
        std::scoped_lock<std::mutex> lock {job_mutex};
    }
    job_cv.notify_all();
}


void JobMap::push(Job&& job){
    std::scoped_lock lock {map_mutex};
    map.try_emplace(job.get_id(), std::move(job));
}

JobInfo JobMap::find(int id){
    
    std::scoped_lock lock {map_mutex};
    
    auto job = map.find(id);
    
    if (job == map.end()){
        return JobInfo{JobStatus::INVALID};     // ID not found, invalid ID
    } else {
        return JobInfo{job->second};     // JobInfo copy constructor utilized here at return
    }

}

void JobMap::update(int id, int result){

    std::scoped_lock<std::mutex> lock {map_mutex};
    auto job = map.find(id);
    assert(job != map.end());
    
    job->second.finish(result);
}

JobInfo & JobInfo::operator=(const Job& rhs){
    
    this->id = rhs.get_id();
    this->fib = rhs.get_fib();
    this->status = rhs.get_status();
    this->result = rhs.get_result();

    return *this;
}

JobInfo::JobInfo(const Job& rhs){

    this->id = rhs.get_id();
    this->fib = rhs.get_fib();
    this->status = rhs.get_status();
    this->result = rhs.get_result();
}