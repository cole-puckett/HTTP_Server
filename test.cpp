#include <cstddef>
#include <string>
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

int main() {

    struct addrinfo hints {}, *results;
    struct sockaddr_storage other_sockaddr {};

    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    int sockfd;

    if (int status; (status = getaddrinfo(NULL, "8080", &hints, &results)) != 0) {
        std::cerr << "error getting address info: " << gai_strerror(status);
        return 1;
    }

    bool connected {false};

    for (struct addrinfo *ptr {results}; ptr != NULL && connected == false; ptr = ptr->ai_next){
        
        void *address;
        char ipstr[INET6_ADDRSTRLEN];
        std::string ip_version;
        struct sockaddr_in *ipv4;
        struct sockaddr_in6 *ipv6;


        if (ptr->ai_family == AF_INET){
            ipv4 = (struct sockaddr_in *) ptr->ai_addr;
            address = &(ipv4->sin_addr.s_addr);
            ip_version = "IPV4";
        } else {
            ipv6 = (struct sockaddr_in6 *) ptr->ai_addr;
            address = &(ipv6->sin6_addr);
            ip_version = "IPV6";
        }

        inet_ntop(ptr->ai_family, address, ipstr, sizeof(ipstr) );
        std::println("{}: {}", ip_version, ipstr);


        if (( sockfd = socket(ptr->ai_family, ptr->ai_socktype, ptr->ai_protocol)) != -1) {
            
            if (bind(sockfd, ptr->ai_addr, ptr->ai_addrlen) != -1) {
                connected = true;
            } else {
                close(sockfd);
                std::cerr << "Failed to bind: " << gai_strerror(errno);
            }
        } else {
            std::cerr << "Socket failed to connect: " << gai_strerror(errno);
        }

    }

    if (listen(sockfd, 20) == -1) {
        std::cerr << "socket failed to listen: " << gai_strerror(errno);
    }

    socklen_t sock_size = sizeof(other_sockaddr);

    int new_fd = accept(sockfd, (struct sockaddr *) &other_sockaddr, &sock_size);

    size_t max_length{1000};
    char buffer[max_length];

    int recv_bytes = recv(new_fd, buffer, max_length - 2, 0);

    if (recv_bytes == -1) {
        std::cerr << "Error receiving: " << gai_strerror(errno);
    } else if (recv_bytes == 0){
        std::cerr << "Cannot receive, socket closed: " << gai_strerror(errno);
    } else {
        char msg[] = "HTTP/1.1 200 OK\r\nServer: localhost:8080\r\nConnection: keep-alive\r\nContent-Length: 0\r\n\r\n";
        std::println("Strlen: {}, sizeof: {}", strlen(msg), sizeof(msg));
        send(new_fd, msg, strlen(msg), 0);
    }

    std::string word = "hello";
    std::cout <<  "Length of \"hello\": " << word.length() << std::endl;

    std::println("testing second connection:");

    int recv_bytes2 = recv(new_fd, buffer, max_length - 2, 0);

    if (recv_bytes2 == -1) {
        std::cerr << "Error receiving: " << gai_strerror(errno);
    } else if (recv_bytes2 == 0){
        std::cerr << "Cannot receive, socket closed: " << gai_strerror(errno);
    } else {
        char msg[] = "HTTP/1.1 200 OK\r\nServer: localhost:8080\r\nConnection: Close\r\nContent-Length: 0\r\n\r\n";
        send(new_fd, msg, strlen(msg), 0);
    }


    close(new_fd);
    close(sockfd);
    
    buffer[recv_bytes] = '\0';

    std::cout << "Message: " << buffer << std::endl;

    freeaddrinfo(results);

    return 0;
}