#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "protocol.hpp"

// Measures how long one address takes to answer, like the "ping" command.
// Implemented in ping_linux.cpp and ping_windows.cpp. Neither needs admin rights.
class Pinger {
public:
    // Takes a numeric IPv4 address such as "192.168.1.1".
    // Throws std::runtime_error if the address or the socket cannot be used.
    explicit Pinger(const std::string& address);
    ~Pinger();

    Latency ping(std::chrono::milliseconds timeout);

private:
    struct System;  // what the operating system needs
    std::unique_ptr<System> system_;
};
