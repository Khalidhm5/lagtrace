#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "thread_pool.hpp"
#include "unique_fd.hpp"

// What the server does for one client. A session is only ever used by one
// thread at a time. It is destroyed when the client leaves.
class Session {
public:
    virtual ~Session() = default;
    // Handles received bytes and appends any reply to `out`.
    // Returns false to close the connection once the reply is sent.
    virtual bool on_data(std::string_view data, std::string& out) = 0;
};

// Repeats back whatever it receives. Used for testing and as a speed baseline.
class EchoSession : public Session {
public:
    bool on_data(std::string_view data, std::string& out) override {
        out.append(data);
        return true;
    }
};

struct ServerOptions {
    std::string bind_address = "127.0.0.1";  // only this computer can connect
    std::uint16_t port = 0;                  // 0 lets Linux pick a free port
    std::size_t workers = 4;
    std::size_t max_clients = 4096;
    std::chrono::milliseconds idle_timeout{10000};
};

// Serves many clients with a few threads.
//
// One thread waits in epoll for clients that have something to say, and gives
// each of them to the thread pool. A quiet client therefore costs no thread.
// EPOLLONESHOT makes epoll go silent about a client until its worker is done,
// so two workers never handle the same client at once.
class TcpServer {
public:
    using SessionFactory = std::function<std::unique_ptr<Session>()>;

    // Starts listening. Throws std::system_error or std::invalid_argument.
    TcpServer(ServerOptions options, SessionFactory make_session);

    std::uint16_t port() const { return port_; }
    std::size_t client_count() const;

    // Serves clients until stop_fd becomes readable. Call once.
    void run(int stop_fd);

private:
    using Clock = std::chrono::steady_clock;

    struct Connection {
        // Held by the worker serving this client. epoll already makes sure there
        // is only one, but C++ does not know that. The lock guarantees that the
        // next worker sees everything the previous one changed.
        std::mutex in_use;
        UniqueFd fd;
        std::unique_ptr<Session> session;
        std::string out;  // reply bytes not sent yet
        std::size_t out_sent = 0;
        bool close_after_send = false;
        std::atomic<Clock::rep> last_active;
    };
    using ConnectionPtr = std::shared_ptr<Connection>;
    enum class SendResult { Done, WouldBlock, Broken };

    void accept_clients();
    void dispatch(int fd, ThreadPool& pool);
    void serve(const ConnectionPtr& connection);
    SendResult send_pending(Connection& connection);
    void wait_for(const ConnectionPtr& connection, std::uint32_t events);
    void close(const ConnectionPtr& connection);
    void disconnect_idle_clients();

    ServerOptions options_;
    SessionFactory make_session_;
    UniqueFd listener_;
    UniqueFd epoll_;
    std::uint16_t port_ = 0;

    mutable std::mutex mutex_;  // protects connections_
    std::unordered_map<int, ConnectionPtr> connections_;
};
