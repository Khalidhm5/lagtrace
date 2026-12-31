#include "monitor.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>

namespace {

// Problems that affect more people come first.
int importance(Cause cause) {
    switch (cause) {
        case Cause::HomeNetwork: return 5;
        case Cause::InternetProvider: return 4;
        case Cause::LocalConnection: return 3;
        case Cause::ThisDevice: return 2;
        case Cause::Healthy: return 1;
        case Cause::NotEnoughData: return 0;
    }
    return 0;
}

bool is_lag(Cause cause) { return importance(cause) >= 2; }

// Short names for the web page's code.
const char* code(Cause cause) {
    switch (cause) {
        case Cause::NotEnoughData: return "measuring";
        case Cause::Healthy: return "healthy";
        case Cause::LocalConnection: return "local";
        case Cause::ThisDevice: return "device";
        case Cause::HomeNetwork: return "home";
        case Cause::InternetProvider: return "provider";
    }
    return "";
}

std::string quoted(const std::string& text) {
    std::string result = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') result += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) result += c;  // our texts have no control characters
    }
    return result + '"';
}

std::string number(const std::optional<double>& value) {
    if (!value) return "null";
    std::ostringstream out;
    out << std::round(*value * 10) / 10;
    return out.str();
}

std::string number(const Latency& latency) {
    return number(latency ? std::optional<double>(static_cast<double>(latency->count()) / 1000.0)
                          : std::nullopt);
}

void write_evidence(std::ostream& out, const Evidence& evidence) {
    out << "\"router\":{\"now\":" << number(evidence.router_now)
        << ",\"normal\":" << number(evidence.router_normal) << ",\"lost\":" << number(evidence.router_lost)
        << "},\"internet\":{\"now\":" << number(evidence.internet_now)
        << ",\"normal\":" << number(evidence.internet_normal)
        << ",\"lost\":" << number(evidence.internet_lost) << '}';
}

template <typename Items, typename Write>
void write_list(std::ostream& out, const Items& items, Write write) {
    out << '[';
    bool first = true;
    for (const auto& item : items) {
        if (!first) out << ',';
        first = false;
        write(item);
    }
    out << ']';
}

}  // namespace

std::uint64_t Monitor::join(const std::string& device) {
    std::lock_guard<std::mutex> lock(mutex_);
    diagnoser_.remove(device);
    Device& entry = devices_[device];
    entry = Device{};
    entry.ticket = next_ticket_++;
    entry.since = std::time(nullptr);
    record(device, "connected", false);
    return entry.ticket;
}

std::optional<Cause> Monitor::add(std::uint64_t ticket, const Report& report) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = devices_.find(report.device);
    if (found == devices_.end() || found->second.ticket != ticket) return std::nullopt;

    diagnoser_.add(report);
    ++reports_total_;
    Device& device = found->second;
    const std::time_t now = std::time(nullptr);
    device.history.push_back(report);
    device.times.push_back(now);
    if (device.history.size() > kHistory) {
        device.history.pop_front();
        device.times.pop_front();
    }

    // Computers report at slightly different moments. When the provider gets
    // slow, the first one to notice looks like the only one with a problem. So a
    // new cause only counts once we see it twice in a row, about a second later.
    const Cause cause = diagnoser_.diagnose(report.device);
    const bool confirmed = cause == device.candidate;
    device.candidate = cause;
    if (confirmed && cause != device.cause) {
        device.cause = cause;
        device.since = now;
        if (is_lag(cause))
            record(report.device, std::string("LAG, likely cause: ") + describe(cause), true);
        else
            record(report.device, describe(cause), false);
    }
    return device.cause;
}

void Monitor::leave(std::uint64_t ticket, const std::string& device) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = devices_.find(device);
    if (found == devices_.end() || found->second.ticket != ticket) return;
    diagnoser_.remove(device);
    devices_.erase(found);
    record(device, "disconnected or went quiet", false);
}

void Monitor::record(const std::string& device, const std::string& text, bool bad) {
    const std::time_t now = std::time(nullptr);
    events_.push_front({now, device, text, bad});
    if (events_.size() > kEvents) events_.pop_back();

    if (!log_changes_) return;
    std::tm local{};
    localtime_r(&now, &local);
    std::cout << std::put_time(&local, "%H:%M:%S") << "  " << device << ": " << text << std::endl;
}

std::string Monitor::metrics() const {
    std::ostringstream out;
    std::lock_guard<std::mutex> lock(mutex_);
    out << "# TYPE lagtrace_reports_total counter\nlagtrace_reports_total " << reports_total_
        << "\n# TYPE lagtrace_devices gauge\nlagtrace_devices " << devices_.size() << '\n';

    // A computer that got no reply has no latency line, so graphs show a gap.
    const auto write_latency = [&](const char* name, Latency Report::*which) {
        out << "# TYPE " << name << " gauge\n";
        for (const auto& [device, entry] : devices_) {
            if (entry.history.empty()) continue;
            if (const Latency& latency = entry.history.back().*which)
                out << name << "{device=\"" << device << "\"} " << static_cast<double>(latency->count()) / 1e6
                    << '\n';
        }
    };
    write_latency("lagtrace_router_latency_seconds", &Report::router);
    write_latency("lagtrace_internet_latency_seconds", &Report::internet);

    out << "# TYPE lagtrace_likely_cause gauge\n";
    for (const auto& [device, entry] : devices_)
        out << "lagtrace_likely_cause{device=\"" << device << "\",cause=\"" << describe(entry.cause)
            << "\"} 1\n";
    return out.str();
}

std::string Monitor::status_json() const {
    std::ostringstream out;
    std::lock_guard<std::mutex> lock(mutex_);

    // Choose what to show when there are many computers: those with lag first.
    std::set<std::string> listed;
    const std::pair<const std::string, Device>* worst = nullptr;
    for (const bool lagging : {true, false})
        for (const auto& item : devices_) {
            if (is_lag(item.second.cause) != lagging) continue;
            if (listed.size() < kMaxListed) listed.insert(item.first);
            if (!worst || importance(item.second.cause) > importance(worst->second.cause)) worst = &item;
        }

    out << "{\"now\":" << std::time(nullptr) << ",\"device_count\":" << devices_.size() << ",\"overall\":";
    if (worst) {
        const auto& [name, device] = *worst;
        const Evidence evidence = summarize(device.history);
        const Advice advice = advise(device.cause, name, evidence);
        out << "{\"cause\":\"" << code(device.cause) << "\",\"device\":" << quoted(name)
            << ",\"since\":" << device.since << ",\"headline\":" << quoted(advice.headline)
            << ",\"summary\":" << quoted(advice.summary) << ",\"steps\":";
        write_list(out, advice.steps, [&](const Step& step) {
            out << "{\"title\":" << quoted(step.title) << ",\"detail\":" << quoted(step.detail) << '}';
        });
        out << ',';
        write_evidence(out, evidence);
        out << '}';
    } else {
        out << "null";
    }

    out << ",\"devices\":";
    std::size_t charted = 0;
    write_list(out, listed, [&](const std::string& name) {
        const Device& device = devices_.at(name);
        out << "{\"name\":" << quoted(name) << ",\"cause\":\"" << code(device.cause)
            << "\",\"text\":" << quoted(describe(device.cause)) << ',';
        write_evidence(out, summarize(device.history));
        if (charted++ < kMaxCharted) {
            out << ",\"history\":{\"time\":";
            write_list(out, device.times, [&](std::time_t time) { out << time; });
            out << ",\"router\":";
            write_list(out, device.history, [&](const Report& report) { out << number(report.router); });
            out << ",\"internet\":";
            write_list(out, device.history, [&](const Report& report) { out << number(report.internet); });
            out << '}';
        }
        out << '}';
    });

    out << ",\"events\":";
    write_list(out, events_, [&](const Event& event) {
        out << "{\"time\":" << event.time << ",\"device\":" << quoted(event.device)
            << ",\"text\":" << quoted(event.text) << ",\"bad\":" << (event.bad ? "true" : "false") << '}';
    });
    out << '}';
    return out.str();
}

MonitorSession::~MonitorSession() {
    if (ticket_ != 0) monitor_.leave(ticket_, device_);
}

bool MonitorSession::on_data(std::string_view data, std::string& out) {
    if (!lines_.feed(data)) {
        out += "ERROR line too long\n";
        return false;
    }
    while (const auto line = lines_.next_line()) {
        const auto report = parse_report(*line);
        if (!report) {
            out += "ERROR not a valid report\n";
            return false;
        }
        if (ticket_ == 0) {
            device_ = report->device;
            ticket_ = monitor_.join(device_);
        } else if (report->device != device_) {
            out += "ERROR one connection is for one computer\n";
            return false;
        }
        const auto cause = monitor_.add(ticket_, *report);
        if (!cause) {
            out += "ERROR another computer took this name\n";
            return false;
        }
        out += std::string("CAUSE ") + describe(*cause) + '\n';
    }
    return true;
}
