#include "web.hpp"

#include "page.hpp"  // made from web/index.html by CMake

namespace {

std::string response(const char* status, const char* type, std::string_view body) {
    std::string out = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type +
                      "\r\nContent-Length: " + std::to_string(body.size()) +
                      "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff"
                      // The page may only use its own code and only talk to this server.
                      "\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
                      "script-src 'unsafe-inline'; connect-src 'self'; img-src data:\r\n\r\n";
    out.append(body);
    return out;
}

}  // namespace

bool WebSession::on_data(std::string_view data, std::string& out) {
    request_.append(data);
    if (request_.size() > 8192) return false;
    if (request_.find("\r\n\r\n") == std::string::npos) return true;  // not complete yet

    const auto asks_for = [this](const char* path) {
        return request_.rfind(std::string("GET ") + path + " ", 0) == 0;
    };
    if (asks_for("/"))
        out += response("200 OK", "text/html; charset=utf-8", kPage);
    else if (asks_for("/api/status"))
        out += response("200 OK", "application/json", monitor_.status_json());
    else if (asks_for("/metrics"))
        out += response("200 OK", "text/plain; version=0.0.4", monitor_.metrics());
    else
        out += response("404 Not Found", "text/plain", "Not found\n");
    return false;
}
