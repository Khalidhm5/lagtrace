#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>

#include "client_socket.hpp"
#include "unique_fd.hpp"

struct ClientSocket::System {
    UniqueFd fd;
};

ClientSocket::ClientSocket() : system_(std::make_unique<System>()) {}
ClientSocket::~ClientSocket() = default;

bool ClientSocket::connected() const { return system_->fd.get() >= 0; }
void ClientSocket::close() { system_->fd.reset(); }

bool ClientSocket::connect(const std::string& host, const std::string& port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (::getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0) return false;
    const std::unique_ptr<addrinfo, decltype(&::freeaddrinfo)> address(found, &::freeaddrinfo);

    UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (fd.get() < 0) return false;
    // On Linux the send timeout also limits how long connect() may take.
    const timeval one_second{1, 0};
    ::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &one_second, sizeof one_second);
    ::setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &one_second, sizeof one_second);
    if (::connect(fd.get(), address->ai_addr, address->ai_addrlen) < 0) return false;
    system_->fd = std::move(fd);
    return true;
}

bool ClientSocket::send_all(const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::send(system_->fd.get(), data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

std::size_t ClientSocket::receive(char* buffer, std::size_t size) {
    while (true) {
        const ssize_t n = ::recv(system_->fd.get(), buffer, size, 0);
        if (n < 0 && errno == EINTR) continue;
        return n > 0 ? static_cast<std::size_t>(n) : 0;
    }
}
