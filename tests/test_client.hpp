#pragma once

#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cstdint>
#include <string>
#include <thread>
#include <utility>

#include "tcp_server.hpp"
#include "unique_fd.hpp"

// A simple blocking client for tests. Gives up after 5 seconds.
class TestClient {
public:
    explicit TestClient(std::uint16_t port) : fd_(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
        const timeval timeout{5, 0};
        ::setsockopt(fd_.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        EXPECT_EQ(::connect(fd_.get(), reinterpret_cast<sockaddr*>(&address), sizeof address), 0);
    }

    int fd() const { return fd_.get(); }

    bool send(const std::string& text) {
        std::size_t sent = 0;
        while (sent < text.size()) {
            const ssize_t n = ::send(fd_.get(), text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
            if (n <= 0) return false;
            sent += static_cast<std::size_t>(n);
        }
        return true;
    }

    std::string receive(std::size_t size) {
        std::string result(size, '\0');
        std::size_t got = 0;
        while (got < size) {
            const ssize_t n = ::recv(fd_.get(), &result[got], size - got, 0);
            if (n <= 0) break;
            got += static_cast<std::size_t>(n);
        }
        result.resize(got);
        return result;
    }

    std::string receive_line() {
        std::string line;
        for (std::string c = receive(1); !c.empty() && c != "\n"; c = receive(1)) line += c;
        return line;
    }

    // True if the server hung up (and did not just stay silent).
    bool closed_by_server() {
        char byte;
        const ssize_t n = ::recv(fd_.get(), &byte, 1, 0);
        return n == 0 || (n < 0 && errno == ECONNRESET);
    }

private:
    UniqueFd fd_;
};

// Runs a server in the background for the length of a test.
class RunningServer {
public:
    RunningServer(ServerOptions options, TcpServer::SessionFactory factory)
        : stop_(::eventfd(0, EFD_CLOEXEC)), server_(std::move(options), std::move(factory)) {
        thread_ = std::thread([this] { server_.run(stop_.get()); });
    }
    ~RunningServer() { stop(); }

    TcpServer& operator*() { return server_; }
    std::uint16_t port() const { return server_.port(); }

    void stop() {
        if (!thread_.joinable()) return;
        const std::uint64_t one = 1;
        EXPECT_EQ(::write(stop_.get(), &one, sizeof one), static_cast<ssize_t>(sizeof one));
        thread_.join();
    }

private:
    UniqueFd stop_;
    TcpServer server_;
    std::thread thread_;
};
