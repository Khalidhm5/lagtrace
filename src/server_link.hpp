#pragma once

#include <optional>
#include <string>
#include <utility>

#include "client_socket.hpp"
#include "protocol.hpp"

// The agent's connection to the LagTrace server.
class ServerLink {
public:
    ServerLink(std::string host, std::string port) : host_(std::move(host)), port_(std::move(port)) {}

    // Sends one report and returns the server's answer line. Connects first if
    // needed. Returns nothing if the server cannot be reached; the next call
    // then tries again. Each network step gives up after one second.
    std::optional<std::string> exchange(const Report& report);

private:
    std::optional<std::string> try_exchange(const std::string& message);

    std::string host_;
    std::string port_;
    ClientSocket socket_;
    LineReader lines_;
};
