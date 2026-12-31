#pragma once

#include <string>
#include <string_view>

#include "monitor.hpp"
#include "tcp_server.hpp"

// A very small web server for three addresses. It answers one request and
// then closes the connection.
//   /            the live page
//   /api/status  the data for that page, as JSON
//   /metrics     the data for Prometheus
class WebSession : public Session {
public:
    explicit WebSession(const Monitor& monitor) : monitor_(monitor) {}
    bool on_data(std::string_view data, std::string& out) override;

private:
    const Monitor& monitor_;
    std::string request_;
};
