#pragma once

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

// A loopback-only UDP forwarder for one synthetic guest. Each direction has
// its own deterministic delay sequence and drops every fiftieth datagram.
class LoopbackLink {
    using Clock = std::chrono::steady_clock;
    struct Datagram {
        Clock::time_point due;
        sockaddr_in destination;
        int socket;
        std::vector<char> bytes;
    };
    struct Socket {
        int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
        Socket() {
            auto address = local(0);
            if (fd < 0 || ::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
                if (fd >= 0) ::close(fd);
                throw std::runtime_error("Cannot create a loopback UDP socket");
            }
        }
        ~Socket() { ::close(fd); }
        Socket(const Socket&) = delete;
    };
    Socket downstream, upstream;
    std::jthread worker;

    static sockaddr_in local(unsigned port) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return address;
    }
    void forward(std::stop_token stop, unsigned hostPort) {
        auto server = local(hostPort), client = local(0);
        std::vector<Datagram> queue;
        int sequence[2]{};
        while (!stop.stop_requested()) {
            for (int direction = 0; direction < 2; ++direction) {
                const bool toClient = direction == 1;
                const int incoming = toClient ? upstream.fd : downstream.fd;
                const int outgoing = toClient ? downstream.fd : upstream.fd;
                char buffer[4096];
                sockaddr_in sender{};
                socklen_t addressSize = sizeof(sender);
                ssize_t size;
                while ((size = ::recvfrom(incoming, buffer, sizeof(buffer), 0,
                                          reinterpret_cast<sockaddr*>(&sender), &addressSize)) >= 0) {
                    if (!toClient) client = sender;
                    int n = ++sequence[direction];
                    if (n % 50 == 0) continue;
                    auto delay = std::chrono::milliseconds(22 + (13 * n + 3 * direction) % 17);
                    queue.push_back({Clock::now() + delay, toClient ? client : server, outgoing,
                                     {buffer, buffer + size}});
                }
            }
            for (auto it = queue.begin(); it != queue.end();) {
                if (it->due > Clock::now()) {
                    ++it;
                    continue;
                }
                ::sendto(it->socket, it->bytes.data(), it->bytes.size(), 0,
                         reinterpret_cast<sockaddr*>(&it->destination), sizeof(it->destination));
                it = queue.erase(it);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
public:
    explicit LoopbackLink(unsigned hostPort)
        : worker([this, hostPort](std::stop_token stop) { forward(stop, hostPort); }) {}
    unsigned port() const {
        sockaddr_in address{};
        socklen_t size = sizeof(address);
        if (::getsockname(downstream.fd, reinterpret_cast<sockaddr*>(&address), &size) < 0)
            throw std::runtime_error("Cannot read the loopback forwarding port");
        return ntohs(address.sin_port);
    }
};
