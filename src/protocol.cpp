#include "protocol.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>

namespace {

constexpr std::string_view kTimeout = "timeout";

bool valid_name(std::string_view name) {
    return !name.empty() && name.size() <= 32 && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
               c == '_';
    });
}

std::string format_latency(const Latency& latency) {
    return latency ? std::to_string(latency->count()) : std::string(kTimeout);
}

// Returns false if the text is not a valid latency.
bool parse_latency(std::string_view text, Latency& out) {
    if (text == kTimeout) {
        out.reset();
        return true;
    }
    std::uint32_t value = 0;
    const char* end = text.data() + text.size();
    const auto [stopped_at, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || stopped_at != end) return false;
    out = std::chrono::microseconds(value);
    return true;
}

}  // namespace

std::string format_report(const Report& report) {
    return "REPORT " + report.device + ' ' + format_latency(report.router) + ' ' +
           format_latency(report.internet) + '\n';
}

std::optional<Report> parse_report(std::string_view line) {
    std::array<std::string_view, 4> fields;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const std::size_t space = line.find(' ');
        const bool last = i + 1 == fields.size();
        if (last != (space == std::string_view::npos)) return std::nullopt;
        fields[i] = line.substr(0, space);
        if (!last) line.remove_prefix(space + 1);
    }

    Report report;
    if (fields[0] != "REPORT" || !valid_name(fields[1]) || !parse_latency(fields[2], report.router) ||
        !parse_latency(fields[3], report.internet))
        return std::nullopt;
    report.device = std::string(fields[1]);
    return report;
}

bool LineReader::feed(std::string_view bytes) {
    buffer_.append(bytes);
    std::size_t start = 0;
    while (true) {
        const std::size_t newline = buffer_.find('\n', start);
        const std::size_t end = newline == std::string::npos ? buffer_.size() : newline;
        if (end - start > kMaxLine) return false;
        if (newline == std::string::npos) return true;
        start = newline + 1;
    }
}

std::optional<std::string> LineReader::next_line() {
    const std::size_t newline = buffer_.find('\n');
    if (newline == std::string::npos) return std::nullopt;
    std::string line = buffer_.substr(0, newline);
    buffer_.erase(0, newline + 1);
    return line;
}
