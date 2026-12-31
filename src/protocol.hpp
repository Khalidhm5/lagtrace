#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// How long a reply took, or nothing if no reply came in time.
using Latency = std::optional<std::chrono::microseconds>;

// One measurement from one computer. Sent as a line of text, for example:
//   REPORT gaming-pc 2100 18000
// The numbers are microseconds (router, then internet); "timeout" means no reply.
struct Report {
    std::string device;
    Latency router;
    Latency internet;
};

// Device names are 1-32 letters, digits, '-' or '_'.
std::string format_report(const Report& report);            // includes the newline
std::optional<Report> parse_report(std::string_view line);  // without the newline

// TCP delivers a stream of bytes, not messages: one read may hold half a line
// or several lines. LineReader collects bytes and hands out complete lines.
class LineReader {
public:
    static constexpr std::size_t kMaxLine = 256;

    // Returns false if a line is too long; the connection should then be closed.
    bool feed(std::string_view bytes);
    std::optional<std::string> next_line();

private:
    std::string buffer_;
};
