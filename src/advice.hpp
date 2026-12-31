#pragma once

#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "diagnosis.hpp"
#include "protocol.hpp"

// What the measurements of one computer say, in milliseconds.
struct Evidence {
    // Middle value of the last 5 checks. Nothing if none of them got a reply.
    std::optional<double> router_now;
    std::optional<double> internet_now;
    // Middle value of all checks that were not slow. Nothing if there are few.
    std::optional<double> router_normal;
    std::optional<double> internet_normal;
    // How many of the last 5 checks got no reply.
    int router_missed = 0;
    int internet_missed = 0;
    bool router_bad = false;  // the same rule as in Diagnoser
    // Percent of checks without a reply in the last minute.
    double router_lost = 0;
    double internet_lost = 0;
};

Evidence summarize(const std::deque<Report>& history);

struct Step {
    std::string title;
    std::string detail;
};

// What is wrong, why we think so, and what to try, best step first.
struct Advice {
    std::string headline;
    std::string summary;
    std::vector<Step> steps;
};

// The steps depend on the measurements, not only on the cause. For example, a
// slow internet and a dead internet need different fixes.
Advice advise(Cause cause, const std::string& device, const Evidence& evidence);
