#include "tcp_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/epoll.h>
#include <sys/socket.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

namespace {

[[noreturn]] void throw_errno(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

bool would_block(int error) { return error == EAGAIN || error == EWOULDBLOCK; }

void watch(int epoll, int fd, std::uint32_t events) {
    epoll_event event{};
    event.events = events;
    event.data.fd = fd;
    if (::epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &event) < 0) throw_errno("epoll_ctl");
}

}  // namespace

TcpServer::TcpServer(ServerOptions options, SessionFactory make_session)
    : options_(std::move(options)),
      make_session_(std::move(make_session)),
      listener_(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)),
      epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (options_.workers == 0) throw std::invalid_argument("at least one worker is needed");
    if (listener_.get() < 0) throw_errno("socket");
    if (epoll_.get() < 0) throw_errno("epoll_create1");

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(options_.port);
    if (::inet_pton(AF_INET, options_.bind_address.c_str(), &address.sin_addr) != 1)
        throw std::invalid_argument("not an IPv4 address: " + options_.bind_address);

    // Allows restarting right away on the same port.
    const int yes = 1;
    if (::setsockopt(listener_.get(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) < 0)
        throw_errno("setsockopt");
    if (::bind(listener_.get(), reinterpret_cast<sockaddr*>(&address), sizeof address) < 0)
        throw_errno("bind");
    if (::listen(listener_.get(), SOMAXCONN) < 0) throw_errno("listen");

    socklen_t length = sizeof address;
    if (::getsockname(listener_.get(), reinterpret_cast<sockaddr*>(&address), &length) < 0)
        throw_errno("getsockname");
    port_ = ntohs(address.sin_port);
}

std::size_t TcpServer::client_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return connections_.size();
}

void TcpServer::run(int stop_fd) {
    watch(epoll_.get(), listener_.get(), EPOLLIN);
    watch(epoll_.get(), stop_fd, EPOLLIN);

    {
        ThreadPool pool(options_.workers);
        const auto check_every = std::clamp<std::chrono::milliseconds>(
            options_.idle_timeout / 4, std::chrono::milliseconds(10), std::chrono::seconds(1));
        auto next_check = Clock::now() + check_every;
        std::array<epoll_event, 256> events;

        for (bool running = true; running;) {
            const int count = ::epoll_wait(epoll_.get(), events.data(), static_cast<int>(events.size()),
                                           static_cast<int>(check_every.count()));
            if (count < 0 && errno != EINTR) throw_errno("epoll_wait");
            for (int i = 0; i < count; ++i) {
                const int fd = events[static_cast<std::size_t>(i)].data.fd;
                if (fd == stop_fd)
                    running = false;
                else if (fd == listener_.get())
                    accept_clients();
                else
                    dispatch(fd, pool);
            }
            if (Clock::now() >= next_check) {
                disconnect_idle_clients();
                next_check = Clock::now() + check_every;
            }
        }
    }  // the pool finishes its current jobs here, before connections are closed

    std::lock_guard<std::mutex> lock(mutex_);
    connections_.clear();
}

void TcpServer::accept_clients() {
    while (true) {
        UniqueFd fd(::accept4(listener_.get(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC));
        if (fd.get() < 0) {
            if (errno == EINTR || errno == ECONNABORTED) continue;
            // Out of file descriptors: pause so that we do not spin at 100% CPU
            // while waiting for a client to leave.
            if (!would_block(errno)) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return;
        }
        // Send small replies at once instead of waiting to group them.
        const int yes = 1;
        ::setsockopt(fd.get(), IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);

        const int number = fd.get();
        auto connection = std::make_shared<Connection>();
        connection->fd = std::move(fd);
        connection->session = make_session_();
        connection->last_active = Clock::now().time_since_epoch().count();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (connections_.size() >= options_.max_clients) continue;  // full: hang up
            connections_.emplace(number, connection);
        }
        epoll_event event{};
        event.events = EPOLLIN | EPOLLONESHOT;
        event.data.fd = number;
        if (::epoll_ctl(epoll_.get(), EPOLL_CTL_ADD, number, &event) < 0) close(connection);
    }
}

void TcpServer::dispatch(int fd, ThreadPool& pool) {
    ConnectionPtr connection;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = connections_.find(fd);
        if (found == connections_.end()) return;
        connection = found->second;
    }
    pool.submit([this, connection = std::move(connection)] {
        std::lock_guard<std::mutex> lock(connection->in_use);
        try {
            serve(connection);
        } catch (...) {
            close(connection);  // for example out of memory: drop only this client
        }
    });
}

void TcpServer::serve(const ConnectionPtr& connection) {
    std::array<char, 16384> buffer;
    // A very busy client goes back in line after 16 rounds, so others get a turn.
    for (int round = 0; round < 16; ++round) {
        // Finish sending before reading more. A client that never reads its
        // replies is not read from either, so it cannot fill up our memory.
        switch (send_pending(*connection)) {
            case SendResult::Broken: return close(connection);
            case SendResult::WouldBlock: return wait_for(connection, EPOLLOUT);
            case SendResult::Done: break;
        }
        if (connection->close_after_send) return close(connection);

        const ssize_t n = ::recv(connection->fd.get(), buffer.data(), buffer.size(), 0);
        if (n == 0) return close(connection);  // client finished normally
        if (n < 0) {
            if (errno == EINTR) continue;
            if (would_block(errno)) return wait_for(connection, EPOLLIN);
            return close(connection);
        }
        connection->last_active = Clock::now().time_since_epoch().count();
        const std::string_view data(buffer.data(), static_cast<std::size_t>(n));
        connection->close_after_send = !connection->session->on_data(data, connection->out);
    }
    // There may be a reply left to send; being writable wakes us up right away.
    wait_for(connection, connection->out.empty() ? EPOLLIN : EPOLLOUT);
}

TcpServer::SendResult TcpServer::send_pending(Connection& connection) {
    while (connection.out_sent < connection.out.size()) {
        // MSG_NOSIGNAL: a vanished client must be an error, not kill the server.
        const ssize_t n = ::send(connection.fd.get(), connection.out.data() + connection.out_sent,
                                 connection.out.size() - connection.out_sent, MSG_NOSIGNAL);
        if (n >= 0) {
            connection.out_sent += static_cast<std::size_t>(n);  // may be only a part
            connection.last_active = Clock::now().time_since_epoch().count();
        } else if (would_block(errno)) {
            return SendResult::WouldBlock;
        } else if (errno != EINTR) {
            return SendResult::Broken;
        }
    }
    connection.out.clear();
    connection.out_sent = 0;
    return SendResult::Done;
}

// Asks epoll to report this client once more. Another worker may get the client
// immediately, so this must be the last thing a worker does with it.
void TcpServer::wait_for(const ConnectionPtr& connection, std::uint32_t events) {
    epoll_event event{};
    event.events = events | EPOLLONESHOT;
    event.data.fd = connection->fd.get();
    if (::epoll_ctl(epoll_.get(), EPOLL_CTL_MOD, event.data.fd, &event) < 0) close(connection);
}

// Removes the client from the list first and closes its socket after that, when
// the last ConnectionPtr goes away. This order matters: Linux reuses the number
// of a closed socket, so a new client could otherwise be mistaken for the old one.
void TcpServer::close(const ConnectionPtr& connection) {
    std::lock_guard<std::mutex> lock(mutex_);
    connections_.erase(connection->fd.get());
}

void TcpServer::disconnect_idle_clients() {
    const auto oldest_allowed = (Clock::now() - options_.idle_timeout).time_since_epoch().count();
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [fd, connection] : connections_) {
        // This only hangs up. epoll then reports the client, and a worker
        // closes it like any other client that left.
        if (connection->last_active < oldest_allowed) ::shutdown(fd, SHUT_RDWR);
    }
}
