// The LagTrace agent: runs on each computer, measures once a second and
// reports to the server. Without --server it works alone.
#include <algorithm>
#include <chrono>
#include <deque>
#include <exception>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

#include "advice.hpp"
#include "diagnosis.hpp"
#include "options.hpp"
#include "ping.hpp"
#include "server_link.hpp"
#include "this_computer.hpp"

namespace {

const char* const kUsage =
    "Usage: lagtrace_agent [--router ROUTER_IP] [--internet 1.1.1.1] [--server HOST] [--port 9000]\n"
    "                      [--name THIS_COMPUTER] [--seconds 0]\n"
    "On Windows, --router can be left out. --seconds 0 means run until Ctrl+C.\n";

void print_latency(const char* label, const Latency& latency) {
    std::cout << label;
    if (latency)
        std::cout << std::fixed << std::setprecision(1) << std::setw(7)
                  << static_cast<double>(latency->count()) / 1000.0 << " ms";
    else
        std::cout << "  no reply";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Options args(argc, argv,
                           {"--router", "--internet", "--server", "--port", "--name", "--seconds"});
        std::string router_ip = args.text("--router", "");
        if (router_ip.empty()) {
            const auto found = find_router();
            if (!found) throw std::invalid_argument("cannot find your router, please add --router");
            router_ip = *found;
        }
        Pinger router(router_ip);
        Pinger internet(args.text("--internet", "1.1.1.1"));
        const std::string name = args.text("--name", computer_name());
        const int seconds = args.number("--seconds", 0, 0, 1000000000);
        const std::string port = std::to_string(args.number("--port", 9000, 1, 65535));

        std::string test_line = format_report({name, std::nullopt, std::nullopt});
        test_line.pop_back();
        if (!parse_report(test_line))
            throw std::invalid_argument("--name must be 1-32 letters, digits, '-' or '_'");

        std::optional<ServerLink> server;
        if (const std::string host = args.text("--server", ""); !host.empty()) server.emplace(host, port);

        std::cout << name << " uses the router " << router_ip << ". Press Ctrl+C to stop.\n" << std::endl;

        const std::chrono::milliseconds timeout{400};  // two of these fit in one second
        Diagnoser alone;
        std::deque<Report> recent;  // the last minute, for the advice
        Cause last_cause = Cause::NotEnoughData;
        auto next = std::chrono::steady_clock::now();
        for (int i = 0; seconds == 0 || i < seconds; ++i) {
            Report report{name, router.ping(timeout), internet.ping(timeout)};
            alone.add(report);
            recent.push_back(report);
            if (recent.size() > 60) recent.pop_front();
            print_latency("Router ", report.router);
            print_latency("   Internet ", report.internet);

            const auto answer = server ? server->exchange(report) : std::nullopt;
            // The server knows more, because it can compare computers.
            constexpr std::string_view kCause = "CAUSE ";
            std::optional<Cause> cause;
            if (answer && answer->rfind(kCause, 0) == 0) cause = cause_from(answer->substr(kCause.size()));
            if (answer && !cause) std::cout << "   Server says: " << *answer;
            if (!answer) cause = alone.diagnose(name);
            if (cause)
                std::cout << "   Likely cause: " << describe(*cause)
                          << (server && !answer ? "   (server not reachable)" : "");
            std::cout << std::endl;

            if (cause && *cause != last_cause) {
                last_cause = *cause;
                const Advice advice = advise(*cause, name, summarize(recent));
                if (!advice.steps.empty())
                    std::cout << "\n  " << advice.headline
                              << "\n  Try this first: " << advice.steps.front().title << ".\n  "
                              << advice.steps.front().detail << "\n"
                              << std::endl;
            }

            // After a slow round, continue from now instead of rushing to catch up.
            next = std::max(next + std::chrono::seconds(1), std::chrono::steady_clock::now());
            std::this_thread::sleep_until(next);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n' << kUsage;
        return 1;
    }
}
