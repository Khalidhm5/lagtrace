// Feeds random bytes to everything that reads data from the network. The
// sanitizers stop the program if it ever touches memory it should not.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#include "monitor.hpp"
#include "protocol.hpp"
#include "web.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view input(reinterpret_cast<const char*>(data), size);

    // A report that was accepted must survive being written and read again.
    if (const auto report = parse_report(input)) {
        std::string line = format_report(*report);
        line.pop_back();
        const auto again = parse_report(line);
        if (!again || again->device != report->device || again->router != report->router ||
            again->internet != report->internet)
            std::abort();
    }

    // The way the bytes are split up must not change the answer.
    Monitor whole_monitor, split_monitor;
    std::string whole_reply, split_reply;
    {
        MonitorSession session(whole_monitor);
        session.on_data(input, whole_reply);
    }
    {
        MonitorSession session(split_monitor);
        for (const char& byte : input)
            if (!session.on_data(std::string_view(&byte, 1), split_reply)) break;
    }
    // A too long line is found earlier when all bytes arrive together.
    if (whole_reply.find("too long") == std::string::npos && whole_reply != split_reply) std::abort();

    std::string page;
    WebSession(whole_monitor).on_data(input, page);
    WebSession(whole_monitor).on_data("GET /api/status HTTP/1.1\r\n\r\n", page);
    return 0;
}
