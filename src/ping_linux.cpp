#include "ping.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <system_error>

#include "unique_fd.hpp"

struct Pinger::System {
    UniqueFd socket;
    std::uint16_t sequence = 0;
};

Pinger::~Pinger() = default;

Pinger::Pinger(const std::string& address) : system_(std::make_unique<System>()) {
    sockaddr_in target{};
    target.sin_family = AF_INET;
    if (::inet_pton(AF_INET, address.c_str(), &target.sin_addr) != 1)
        throw std::runtime_error("not an IPv4 address: " + address);

    // Linux's "ping socket": sends pings without needing administrator rights.
    // Linux fills in the ID and checksum, and only gives us our own replies.
    system_->socket = UniqueFd(::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_ICMP));
    if (system_->socket.get() < 0) throw std::system_error(errno, std::generic_category(), "ping socket");
    if (::connect(system_->socket.get(), reinterpret_cast<sockaddr*>(&target), sizeof target) < 0)
        throw std::system_error(errno, std::generic_category(), "cannot reach " + address);
}

Latency Pinger::ping(std::chrono::milliseconds timeout) {
    using Clock = std::chrono::steady_clock;  // never jumps, unlike the wall clock

    icmphdr request{};
    request.type = ICMP_ECHO;
    request.un.echo.sequence = htons(++system_->sequence);

    const auto start = Clock::now();
    const auto deadline = start + timeout;
    if (::send(system_->socket.get(), &request, sizeof request, 0) < 0) return std::nullopt;

    while (true) {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
        if (left.count() <= 0) return std::nullopt;
        pollfd waiting{system_->socket.get(), POLLIN, 0};
        const int ready = ::poll(&waiting, 1, static_cast<int>(left.count()));
        if (ready < 0 && errno != EINTR) return std::nullopt;
        if (ready <= 0) continue;

        std::array<char, 256> buffer;
        const ssize_t n = ::recv(system_->socket.get(), buffer.data(), buffer.size(), 0);
        const auto now = Clock::now();
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            return std::nullopt;  // for example "host unreachable"
        }
        if (static_cast<std::size_t>(n) < sizeof(icmphdr)) continue;
        icmphdr reply;
        std::memcpy(&reply, buffer.data(), sizeof reply);
        // Skip late answers to earlier pings; they would give a wrong time.
        if (reply.type != ICMP_ECHOREPLY || reply.un.echo.sequence != request.un.echo.sequence) continue;
        return std::chrono::duration_cast<std::chrono::microseconds>(now - start);
    }
}
