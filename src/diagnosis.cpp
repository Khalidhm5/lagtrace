#include "diagnosis.hpp"

#include <algorithm>

namespace {

// True unless at least kBadNeeded of the recent results were slow or missing.
bool is_ok(const std::deque<Report>& reports, Latency Report::*which, std::chrono::microseconds limit) {
    const auto bad = std::count_if(reports.begin(), reports.end(), [&](const Report& report) {
        const Latency& latency = report.*which;
        return !latency || *latency > limit;
    });
    return static_cast<std::size_t>(bad) < Diagnoser::kBadNeeded;
}

}  // namespace

const char* describe(Cause cause) {
    switch (cause) {
        case Cause::NotEnoughData: return "still measuring";
        case Cause::Healthy: return "no lag";
        case Cause::LocalConnection: return "this computer, its Wi-Fi or the router";
        case Cause::ThisDevice: return "this computer or its Wi-Fi";
        case Cause::HomeNetwork: return "the router or home Wi-Fi";
        case Cause::InternetProvider: return "the internet provider";
    }
    return "unknown";
}

std::optional<Cause> cause_from(std::string_view description) {
    for (const Cause cause : {Cause::NotEnoughData, Cause::Healthy, Cause::LocalConnection, Cause::ThisDevice,
                              Cause::HomeNetwork, Cause::InternetProvider})
        if (description == describe(cause)) return cause;
    return std::nullopt;
}

void Diagnoser::count(const Device& device, int change) {
    if (!device.ready) return;
    ready_ += change;
    if (device.router_ok) router_ok_ += change;
    if (device.internet_ok) internet_ok_ += change;
}

void Diagnoser::add(const Report& report) {
    Device& device = devices_[report.device];
    count(device, -1);
    device.reports.push_back(report);
    if (device.reports.size() > kWindow) device.reports.pop_front();
    device.ready = device.reports.size() == kWindow;
    device.router_ok = is_ok(device.reports, &Report::router, kSlowRouter);
    device.internet_ok = is_ok(device.reports, &Report::internet, kSlowInternet);
    count(device, +1);
}

void Diagnoser::remove(const std::string& name) {
    const auto found = devices_.find(name);
    if (found == devices_.end()) return;
    count(found->second, -1);
    devices_.erase(found);
}

Cause Diagnoser::diagnose(const std::string& name) const {
    const auto found = devices_.find(name);
    if (found == devices_.end() || !found->second.ready) return Cause::NotEnoughData;
    const Device& mine = found->second;

    if (mine.router_ok && mine.internet_ok) return Cause::Healthy;
    if (!mine.router_ok) {
        // Mine is not OK, so any computer counted in router_ok_ is another one.
        if (ready_ == 1) return Cause::LocalConnection;
        return router_ok_ > 0 ? Cause::ThisDevice : Cause::HomeNetwork;
    }
    // My path to the router is fine, so the problem is beyond it, unless
    // another computer on the same router reaches the internet without trouble.
    return internet_ok_ > 0 ? Cause::ThisDevice : Cause::InternetProvider;
}
