#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>

#include "advice.hpp"
#include "diagnosis.hpp"
#include "protocol.hpp"
#include "tcp_server.hpp"

// The shared state of LagTrace: every connected computer and its latest results.
// Safe to use from many threads.
class Monitor {
public:
    static constexpr std::size_t kHistory = 300;   // five minutes per computer
    static constexpr std::size_t kEvents = 30;     // latest changes to show
    static constexpr std::size_t kMaxListed = 50;  // computers on the web page
    static constexpr std::size_t kMaxCharted = 8;  // computers with a line in the charts

    explicit Monitor(bool log_changes = false) : log_changes_(log_changes) {}

    // Registers a computer and returns its ticket. If the name is already in
    // use, the newest connection wins, so a computer that lost its connection
    // can come back before the old one has timed out.
    std::uint64_t join(const std::string& device);
    // Returns nothing if the ticket is no longer valid.
    std::optional<Cause> add(std::uint64_t ticket, const Report& report);
    void leave(std::uint64_t ticket, const std::string& device);

    std::string metrics() const;      // in the text format Prometheus reads
    std::string status_json() const;  // everything the web page shows

private:
    struct Device {
        std::uint64_t ticket = 0;
        std::deque<Report> history;
        std::deque<std::time_t> times;           // when each report arrived
        Cause cause = Cause::NotEnoughData;      // what we tell people
        Cause candidate = Cause::NotEnoughData;  // the newest result, not confirmed yet
        std::time_t since = 0;                   // when `cause` started
    };
    struct Event {
        std::time_t time;
        std::string device;
        std::string text;
        bool bad;
    };
    void record(const std::string& device, const std::string& text, bool bad);

    const bool log_changes_;
    mutable std::mutex mutex_;  // protects everything below
    Diagnoser diagnoser_;
    std::map<std::string, Device> devices_;
    std::deque<Event> events_;  // newest first
    std::uint64_t next_ticket_ = 1;
    std::uint64_t reports_total_ = 0;
};

// Talks to one computer: reads "REPORT ..." lines and answers "CAUSE ..." lines.
class MonitorSession : public Session {
public:
    explicit MonitorSession(Monitor& monitor) : monitor_(monitor) {}
    ~MonitorSession() override;
    bool on_data(std::string_view data, std::string& out) override;

private:
    Monitor& monitor_;
    LineReader lines_;
    std::string device_;
    std::uint64_t ticket_ = 0;
};
