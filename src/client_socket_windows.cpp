// clang-format off: winsock2.h has to come before the other Windows headers.
#include <winsock2.h>
#include <ws2tcpip.h>
// clang-format on

#include <stdexcept>

#include "client_socket.hpp"

namespace {

// Windows wants its network library switched on once before the first use.
void start_winsock() {
    static const int result = [] {
        WSADATA data;
        return ::WSAStartup(MAKEWORD(2, 2), &data);
    }();
    if (result != 0) throw std::runtime_error("cannot start the Windows network library");
}

}  // namespace

struct ClientSocket::System {
    SOCKET socket = INVALID_SOCKET;
    ~System() { close(); }
    void close() {
        if (socket != INVALID_SOCKET) ::closesocket(socket);
        socket = INVALID_SOCKET;
    }
};

ClientSocket::ClientSocket() : system_(std::make_unique<System>()) { start_winsock(); }
ClientSocket::~ClientSocket() = default;

bool ClientSocket::connected() const { return system_->socket != INVALID_SOCKET; }
void ClientSocket::close() { system_->close(); }

bool ClientSocket::connect(const std::string& host, const std::string& port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (::getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0) return false;
    const std::unique_ptr<addrinfo, decltype(&::freeaddrinfo)> address(found, &::freeaddrinfo);

    System attempt;
    attempt.socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (attempt.socket == INVALID_SOCKET) return false;

    // Windows has no time limit for connect(), so connect in the background and
    // wait at most one second for the result.
    u_long background = 1;
    ::ioctlsocket(attempt.socket, FIONBIO, &background);
    if (::connect(attempt.socket, address->ai_addr, static_cast<int>(address->ai_addrlen)) != 0) {
        if (::WSAGetLastError() != WSAEWOULDBLOCK) return false;
        fd_set writable, failed;
        FD_ZERO(&writable);
        FD_ZERO(&failed);
        FD_SET(attempt.socket, &writable);
        FD_SET(attempt.socket, &failed);
        const timeval one_second{1, 0};
        if (::select(0, nullptr, &writable, &failed, &one_second) <= 0) return false;
        if (!FD_ISSET(attempt.socket, &writable)) return false;
    }
    background = 0;
    ::ioctlsocket(attempt.socket, FIONBIO, &background);

    const DWORD one_second = 1000;
    const char* value = reinterpret_cast<const char*>(&one_second);
    ::setsockopt(attempt.socket, SOL_SOCKET, SO_SNDTIMEO, value, sizeof one_second);
    ::setsockopt(attempt.socket, SOL_SOCKET, SO_RCVTIMEO, value, sizeof one_second);
    std::swap(system_->socket, attempt.socket);  // `attempt` closes the old one
    return true;
}

bool ClientSocket::send_all(const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const int n = ::send(system_->socket, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

std::size_t ClientSocket::receive(char* buffer, std::size_t size) {
    const int n = ::recv(system_->socket, buffer, static_cast<int>(size), 0);
    return n > 0 ? static_cast<std::size_t>(n) : 0;
}
