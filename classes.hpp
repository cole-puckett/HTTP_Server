#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>

class socketThread {
    int sockfd;
    int new_fd;
    struct addrinfo hints{};
    struct addrinfo *results;
    int address_status;
    int recv_bytes;
};

// master thread that will handle the setup of sockets and then the delegation to worker threads
class masterThread {
    private:
        socketThread socket;
    public:
        masterThread();
        ~masterThread();
        int get_addrinfo();
        void setup();
        int get_fd();
};