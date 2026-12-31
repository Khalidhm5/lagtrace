#pragma once

#include <cstddef>
#include <memory>
#include <string>

// A TCP connection to a server, for the agent. Every step gives up after one
// second. Implemented in client_socket_linux.cpp and client_socket_windows.cpp.
class ClientSocket {
public:
    ClientSocket();
    ~ClientSocket();

    bool connect(const std::string& host, const std::string& port);
    bool connected() const;
    void close();

    bool send_all(const std::string& data);
    // Returns the number of bytes received, or 0 if the connection is gone or slow.
    std::size_t receive(char* buffer, std::size_t size);

private:
    struct System;
    std::unique_ptr<System> system_;
};
