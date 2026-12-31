#include "server_link.hpp"

#include <array>

std::optional<std::string> ServerLink::exchange(const Report& report) {
    if (!socket_.connected()) {
        if (!socket_.connect(host_, port_)) return std::nullopt;
        lines_ = LineReader{};
    }
    auto answer = try_exchange(format_report(report));
    if (!answer) socket_.close();
    return answer;
}

std::optional<std::string> ServerLink::try_exchange(const std::string& message) {
    if (!socket_.send_all(message)) return std::nullopt;
    while (true) {
        if (auto line = lines_.next_line()) return line;
        std::array<char, 512> buffer;
        const std::size_t size = socket_.receive(buffer.data(), buffer.size());
        if (size == 0 || !lines_.feed({buffer.data(), size})) return std::nullopt;
    }
}
