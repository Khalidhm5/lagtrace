// clang-format off: winsock2.h has to come before the other Windows headers.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
// clang-format on

#include <array>
#include <stdexcept>

#include "ping.hpp"

struct Pinger::System {
    HANDLE handle = INVALID_HANDLE_VALUE;
    IPAddr address = 0;
    ~System() {
        if (handle != INVALID_HANDLE_VALUE) ::IcmpCloseHandle(handle);
    }
};

Pinger::~Pinger() = default;

Pinger::Pinger(const std::string& address) : system_(std::make_unique<System>()) {
    in_addr target{};
    if (::inet_pton(AF_INET, address.c_str(), &target) != 1)
        throw std::runtime_error("not an IPv4 address: " + address);
    system_->address = target.s_addr;
    system_->handle = ::IcmpCreateFile();
    if (system_->handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Windows did not allow pings");
}

Latency Pinger::ping(std::chrono::milliseconds timeout) {
    using Clock = std::chrono::steady_clock;

    // Room for the answer, plus the 8 bytes Windows asks for in case of an error.
    alignas(ICMP_ECHO_REPLY) std::array<char, sizeof(ICMP_ECHO_REPLY) + 64> buffer;
    const auto start = Clock::now();
    const DWORD replies =
        ::IcmpSendEcho(system_->handle, system_->address, nullptr, 0, nullptr, buffer.data(),
                       static_cast<DWORD>(buffer.size()), static_cast<DWORD>(timeout.count()));
    // Windows only reports whole milliseconds, so we measure the time ourselves.
    const auto elapsed = Clock::now() - start;
    if (replies == 0 || elapsed > timeout) return std::nullopt;
    const auto* reply = reinterpret_cast<const ICMP_ECHO_REPLY*>(buffer.data());
    if (reply->Status != IP_SUCCESS) return std::nullopt;  // for example "host unreachable"
    return std::chrono::duration_cast<std::chrono::microseconds>(elapsed);
}
