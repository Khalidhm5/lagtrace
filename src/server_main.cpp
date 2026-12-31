// The LagTrace server: collects reports from many computers.
#include <sys/resource.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <system_error>
#include <thread>

#include "monitor.hpp"
#include "options.hpp"
#include "tcp_server.hpp"
#include "web.hpp"

namespace {

const char* const kUsage =
    "Usage: lagtrace_server [--port 9000] [--bind 127.0.0.1] [--workers N] [--max-clients 4096]\n"
    "                       [--idle-seconds 10] [--web-port 8080] [--mode monitor|echo] [--log 1]\n"
    "Use --bind 0.0.0.0 to accept other computers. --web-port 0 turns the web page off.\n";

// Turns Ctrl+C into something epoll can wait for, next to the sockets.
// Must run before any thread starts, so that every thread ignores the signal.
UniqueFd make_stop_fd() {
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (pthread_sigmask(SIG_BLOCK, &signals, nullptr) != 0) throw std::runtime_error("cannot block signals");
    UniqueFd fd(::signalfd(-1, &signals, SFD_CLOEXEC));
    if (fd.get() < 0) throw std::system_error(errno, std::generic_category(), "signalfd");
    return fd;
}

// Every client needs a file descriptor, and the usual limit can be only 1024.
void raise_file_limit() {
    rlimit limit{};
    if (::getrlimit(RLIMIT_NOFILE, &limit) == 0) {
        limit.rlim_cur = limit.rlim_max;
        ::setrlimit(RLIMIT_NOFILE, &limit);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Options args(argc, argv,
                           {"--port", "--bind", "--workers", "--max-clients", "--idle-seconds", "--web-port",
                            "--mode", "--log"});
        const int cores = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));

        ServerOptions options;
        options.bind_address = args.text("--bind", "127.0.0.1");
        options.port = static_cast<std::uint16_t>(args.number("--port", 9000, 0, 65535));
        options.workers = static_cast<std::size_t>(args.number("--workers", std::min(cores, 4), 1, 256));
        options.max_clients = static_cast<std::size_t>(args.number("--max-clients", 4096, 1, 1000000));
        options.idle_timeout = std::chrono::seconds(args.number("--idle-seconds", 10, 1, 86400));
        const std::string mode = args.text("--mode", "monitor");
        if (mode != "monitor" && mode != "echo") throw std::invalid_argument("--mode is monitor or echo");
        const int web_port = args.number("--web-port", 8080, 0, 65535);

        raise_file_limit();
        const UniqueFd stop = make_stop_fd();
        Monitor monitor(args.number("--log", 1, 0, 1) == 1);

        TcpServer server(options, [&]() -> std::unique_ptr<Session> {
            if (mode == "echo") return std::make_unique<EchoSession>();
            return std::make_unique<MonitorSession>(monitor);
        });

        std::optional<TcpServer> web;
        std::thread web_thread;
        if (web_port != 0) {
            ServerOptions web_options = options;
            web_options.port = static_cast<std::uint16_t>(web_port);
            web_options.workers = 1;
            web_options.max_clients = 64;
            web.emplace(web_options, [&] { return std::make_unique<WebSession>(monitor); });
            web_thread = std::thread([&] {
                try {
                    web->run(stop.get());
                } catch (const std::exception& error) {
                    std::cerr << "Web page stopped: " << error.what() << std::endl;
                }
            });
        }

        std::cout << "LagTrace " << mode << " server on " << options.bind_address << ':' << server.port()
                  << " with " << options.workers << " workers (Ctrl+C to stop)" << std::endl;
        if (web) std::cout << "Open http://localhost:" << web->port() << " in your browser" << std::endl;
        int exit_code = 0;
        try {
            server.run(stop.get());
        } catch (const std::exception& error) {
            std::cerr << "Error: " << error.what() << std::endl;
            exit_code = 1;
            ::kill(::getpid(), SIGTERM);  // also stops the web thread
        }
        if (web_thread.joinable()) web_thread.join();
        std::cout << "Stopped cleanly" << std::endl;
        return exit_code;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n' << kUsage;
        return 1;
    }
}
