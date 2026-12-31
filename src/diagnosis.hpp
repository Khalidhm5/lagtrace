#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "protocol.hpp"

enum class Cause {
    NotEnoughData,
    Healthy,
    LocalConnection,   // only one computer reports: could be it, its Wi-Fi or the router
    ThisDevice,        // other computers are fine, so it is this one or its Wi-Fi
    HomeNetwork,       // every computer is slow to reach the router
    InternetProvider,  // the router is fast, but the internet is slow for everyone
};

const char* describe(Cause cause);
std::optional<Cause> cause_from(std::string_view description);  // the opposite of describe()

// Remembers the latest reports of each computer and works out the likely cause
// of lag. It compares computers, so it can only point to the *likely* cause.
// Not safe to use from several threads at once without a lock.
class Diagnoser {
public:
    // A reply slower than this counts as bad. A timeout always does.
    static constexpr std::chrono::milliseconds kSlowRouter{30};
    static constexpr std::chrono::milliseconds kSlowInternet{100};
    // Lag means at least 3 bad results in the last 5, so one blip is ignored.
    static constexpr std::size_t kWindow = 5;
    static constexpr std::size_t kBadNeeded = 3;

    void add(const Report& report);
    void remove(const std::string& device);  // call when a computer disconnects
    Cause diagnose(const std::string& device) const;

private:
    struct Device {
        std::deque<Report> reports;
        bool ready = false;  // has enough reports to judge
        bool router_ok = false;
        bool internet_ok = false;
    };
    void count(const Device& device, int change);

    std::map<std::string, Device> devices_;
    // Totals over all ready computers. Keeping them up to date here means
    // diagnose() does not have to look at every computer each time.
    int ready_ = 0;
    int router_ok_ = 0;
    int internet_ok_ = 0;
};
