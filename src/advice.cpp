#include "advice.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace {

constexpr std::size_t kNow = Diagnoser::kWindow;  // checks that describe "now"
constexpr std::size_t kMinute = 60;               // checks in the last minute, one per second

double to_ms(std::chrono::microseconds latency) { return static_cast<double>(latency.count()) / 1000.0; }

std::optional<double> middle(std::vector<double> values) {
    if (values.empty()) return std::nullopt;
    const auto half = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), half, values.end());
    return *half;
}

struct Summary {
    std::optional<double> now;
    std::optional<double> normal;
    int missed = 0;
    std::size_t bad = 0;
    double lost = 0;
};

Summary summarize_one(const std::deque<Report>& history, Latency Report::*which,
                      std::chrono::microseconds slow) {
    Summary result;
    std::vector<double> now, normal;
    std::size_t lost = 0;
    for (std::size_t i = 0; i < history.size(); ++i) {
        const std::size_t age = history.size() - 1 - i;
        const Latency& latency = history[i].*which;
        if (age < kNow && (!latency || *latency > slow)) ++result.bad;
        if (age < kNow && !latency) ++result.missed;
        if (!latency) {
            if (age < kMinute) ++lost;
            continue;
        }
        if (age < kNow) now.push_back(to_ms(*latency));
        if (*latency <= slow) normal.push_back(to_ms(*latency));
    }
    result.now = middle(now);
    if (normal.size() >= kNow) result.normal = middle(normal);
    if (!history.empty())
        result.lost =
            100.0 * static_cast<double>(lost) / static_cast<double>(std::min(history.size(), kMinute));
    return result;
}

std::string ms(double value) {
    if (value < 1) return "under 1 ms";
    return std::to_string(std::lround(value)) + " ms";
}

std::string target_first(std::string target) {
    target[0] = 'T';  // both targets start with "the"
    return target;
}

// "laptop needs 95 ms to reach the router, normally 2 ms."
std::string measured(const std::string& device, const std::string& target, const std::optional<double>& now,
                     const std::optional<double>& normal, int missed) {
    if (!now) return device + " gets no reply from " + target + ".";
    if (missed >= 2)
        return target_first(target) + " did not answer " + std::to_string(missed) +
               " of the last 5 checks from " + device + ".";
    std::string text = device + " needs " + ms(*now) + " to reach " + target;
    if (normal) text += ", normally " + ms(*normal);
    return text + ".";
}

}  // namespace

Evidence summarize(const std::deque<Report>& history) {
    const Summary router = summarize_one(history, &Report::router, Diagnoser::kSlowRouter);
    const Summary internet = summarize_one(history, &Report::internet, Diagnoser::kSlowInternet);
    return {router.now,
            internet.now,
            router.normal,
            internet.normal,
            router.missed,
            internet.missed,
            router.bad >= Diagnoser::kBadNeeded,
            router.lost,
            internet.lost};
}

Advice advise(Cause cause, const std::string& device, const Evidence& evidence) {
    const std::string router =
        measured(device, "the router", evidence.router_now, evidence.router_normal, evidence.router_missed);
    const std::string internet = measured(device, "the internet", evidence.internet_now,
                                          evidence.internet_normal, evidence.internet_missed);

    switch (cause) {
        case Cause::NotEnoughData: return {"Measuring your connection", "This takes about six seconds.", {}};

        case Cause::Healthy:
            return {"No lag right now", "Your router and the internet both answer quickly.", {}};

        case Cause::ThisDevice:
            if (evidence.router_bad)
                return {
                    "The link between " + device + " and your router is slow",
                    router +
                        " Another computer reaches the same router without trouble, so the router is "
                        "probably fine.",
                    {{"Plug " + device + " in with a network cable",
                      "This is the quickest test. If the lag stops within a few seconds, the Wi-Fi was the "
                      "problem, and staying on the cable is the best fix. Already on a cable? Try another "
                      "cable "
                      "and another port on the router."},
                     {"Move closer to the router",
                      "Walls, metal and distance weaken Wi-Fi. Even a different spot in the same room can "
                      "help."},
                     {"Switch to the 5 GHz or 6 GHz Wi-Fi",
                      "It is less crowded than 2.4 GHz, but does not reach as far. Use it when you are near "
                      "the "
                      "router."},
                     {"Pause downloads on " + device,
                      "Game updates and cloud backups can fill the Wi-Fi link. In Windows, open Task Manager "
                      "and "
                      "sort by Network to find them."},
                     {"Update the Wi-Fi driver",
                      "If it keeps coming back, get the newest driver from the maker of the computer or "
                      "Wi-Fi "
                      "card."}}};
            return {"Something on " + device + " is slowing its internet",
                    internet + " Its link to the router is fine, and another computer has normal internet.",
                    {{"Pause downloads and uploads on " + device,
                      "Look for game updates, cloud backups and video uploads. In Windows, open Task Manager "
                      "and sort "
                      "by Network. The lag should stop within a few seconds."},
                     {"Turn off the VPN",
                      "A VPN sends your traffic on a detour. If turning it off helps, choose a VPN server "
                      "closer to "
                      "you."},
                     {"Restart " + device, "This clears programs that are stuck and use the network."},
                     {"Check the router's settings",
                      "Some routers limit or give low priority to single devices. Look for QoS or parental "
                      "controls."}}};

        case Cause::HomeNetwork:
            return {"Your router or home Wi-Fi is slow",
                    router + " Every computer has this problem, so it is something they share.",
                    {{"Pause big downloads on all devices",
                      "Phones, TVs and consoles count too. One of them can keep the router or the Wi-Fi "
                      "busy. This takes "
                      "nobody offline, so try it before a restart."},
                     {"Restart the router",
                      "Unplug it, wait 30 seconds and plug it back in. It needs a few minutes to start. "
                      "Everyone at "
                      "home will be offline during that time."},
                     {"Connect one computer with a cable",
                      "If that one gets fast, the Wi-Fi is the problem, not the router. Then try another "
                      "Wi-Fi channel "
                      "in the router's settings."},
                     {"Give the router some air",
                      "Put it in the open, high up and away from metal and microwaves. Routers slow down "
                      "when they get "
                      "hot."},
                     {"Update the router's software",
                      "If this happens every few days, install the newest version. An old router may need "
                      "replacing."}}};

        case Cause::LocalConnection:
            return {
                "The link to your router is slow",
                router +
                    " Only one computer is reporting, so it could be the computer, its Wi-Fi or the router.",
                {{"Run LagTrace on a second computer",
                  "Then it can compare them and tell you if the problem is this computer or the router."},
                 {"Plug " + device + " in with a network cable",
                  "If the lag stops within a few seconds, the Wi-Fi was the problem."},
                 {"Restart the router", "Unplug it, wait 30 seconds and plug it back in."},
                 {"Pause big downloads", "Check this computer first, then the other devices in your home."}}};

        case Cause::InternetProvider:
            if (!evidence.internet_now)
                return {
                    "The internet is not answering",
                    "Your router answers, but nothing comes back from the internet. Your home network looks "
                    "fine.",
                    {{"Check for an outage",
                      "Use your phone with Wi-Fi turned off and open your provider's status page. If there "
                      "is an "
                      "outage, you can only wait."},
                     {"Restart the modem",
                      "Unplug it, wait 30 seconds and plug it back in. If the modem and router are separate "
                      "boxes, "
                      "start the modem first. Give it five minutes."},
                     {"Check the cable from the wall",
                      "Make sure it is tight on both ends. A red or blinking internet light on the modem "
                      "means it "
                      "has no signal."},
                     {"Contact your provider",
                      "Tell them your router answers but the internet does not. The message below has your "
                      "measurements."},
                     {"Do websites still open?",
                      "Then only the test address is not answering. Start the agent with another one, such "
                      "as "
                      "--internet 8.8.8.8."}}};
            return {
                evidence.internet_missed >= 2
                    ? "Your internet keeps dropping out, but your home network is fine"
                    : "Your internet is slow, but your home network is fine",
                internet + " The router itself answers quickly, so the delay starts after it.",
                {{"Pause all big downloads and uploads for a minute",
                  "Do this on every device at home. If the lag stops, your connection was full and your "
                  "provider "
                  "is not at fault. To fix that for good, turn on SQM or QoS in your router and set it to "
                  "about 90% "
                  "of your internet speed."},
                 {"Restart the modem and router",
                  "Unplug both, wait 30 seconds and start the modem first. Doing this once is enough."},
                 {"Notice when it happens",
                  "Write down the times. Lag every evening often means that your provider's network is "
                  "crowded, "
                  "and the times help them find it."},
                 {"Contact your provider",
                  "If it is still slow with no downloads running, send them the message below. It has your "
                  "measurements."}}};
    }
    return {};
}
