#include "advice.hpp"

#include <gtest/gtest.h>

#include <deque>
#include <string>

using std::chrono::milliseconds;

namespace {

std::deque<Report> reports(int count, Latency router, Latency internet) {
    return std::deque<Report>(static_cast<std::size_t>(count), Report{"laptop", router, internet});
}

std::deque<Report> operator+(std::deque<Report> a, const std::deque<Report>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

const Latency kRouter = milliseconds(2);
const Latency kInternet = milliseconds(20);

}  // namespace

TEST(Summarize, ComparesNowWithNormal) {
    const Evidence e =
        summarize(reports(60, kRouter, kInternet) + reports(20, milliseconds(95), milliseconds(150)));
    EXPECT_EQ(e.router_now, 95);
    EXPECT_EQ(e.router_normal, 2);
    EXPECT_EQ(e.internet_now, 150);
    EXPECT_EQ(e.internet_normal, 20);
    EXPECT_TRUE(e.router_bad);
    EXPECT_EQ(e.router_lost, 0);
}

TEST(Summarize, CountsMissingReplies) {
    const Evidence e = summarize(reports(100, kRouter, kInternet) + reports(15, kRouter, std::nullopt));
    EXPECT_FALSE(e.internet_now);
    EXPECT_EQ(e.internet_missed, 5);
    EXPECT_EQ(e.internet_lost, 25);  // 15 of the last 60
    EXPECT_FALSE(e.router_bad);
}

TEST(Summarize, HandlesLittleOrNoData) {
    const Evidence none = summarize({});
    EXPECT_FALSE(none.router_now);
    EXPECT_FALSE(none.router_normal);
    EXPECT_EQ(none.router_lost, 0);
    EXPECT_FALSE(summarize(reports(2, kRouter, kInternet)).router_normal);
}

TEST(AdviceTest, EveryLagHasStepsAndNoLagHasNone) {
    const Evidence e = summarize(reports(10, milliseconds(95), milliseconds(150)));
    for (const Cause cause :
         {Cause::LocalConnection, Cause::ThisDevice, Cause::HomeNetwork, Cause::InternetProvider}) {
        const Advice advice = advise(cause, "laptop", e);
        EXPECT_FALSE(advice.headline.empty());
        EXPECT_GE(advice.steps.size(), 3u) << describe(cause);
        for (const Step& step : advice.steps) EXPECT_FALSE(step.title.empty() || step.detail.empty());
    }
    EXPECT_TRUE(advise(Cause::Healthy, "laptop", e).steps.empty());
    EXPECT_TRUE(advise(Cause::NotEnoughData, "laptop", e).steps.empty());
}

TEST(AdviceTest, BadWifiAndBusyComputerGetDifferentFixes) {
    const Advice wifi =
        advise(Cause::ThisDevice, "laptop",
               summarize(reports(60, kRouter, kInternet) + reports(5, milliseconds(95), milliseconds(120))));
    EXPECT_TRUE(contains(wifi.steps.front().title, "network cable"));
    EXPECT_TRUE(contains(wifi.summary, "laptop needs 95 ms to reach the router, normally 2 ms."));

    const Advice busy =
        advise(Cause::ThisDevice, "laptop", summarize(reports(5, kRouter, milliseconds(150))));
    EXPECT_TRUE(contains(busy.steps.front().title, "Pause downloads"));
}

TEST(AdviceTest, SlowAndDeadInternetGetDifferentFixes) {
    const Advice slow =
        advise(Cause::InternetProvider, "laptop", summarize(reports(5, kRouter, milliseconds(150))));
    EXPECT_TRUE(contains(slow.steps.front().title, "Pause all big downloads"));
    const Advice dead =
        advise(Cause::InternetProvider, "laptop", summarize(reports(5, kRouter, std::nullopt)));
    EXPECT_EQ(dead.headline, "The internet is not answering");
    EXPECT_TRUE(contains(dead.steps.front().title, "outage"));
}

// The few replies that arrive are fast, but saying "needs 2 ms" would be misleading.
TEST(AdviceTest, ExplainsMissingRepliesInsteadOfAGoodTime) {
    const auto history = reports(2, kRouter, kInternet) + reports(3, std::nullopt, std::nullopt);
    const Advice advice = advise(Cause::ThisDevice, "laptop", summarize(history));
    EXPECT_TRUE(contains(advice.summary, "The router did not answer 3 of the last 5 checks from laptop."));
    EXPECT_TRUE(contains(advice.steps.front().title, "network cable"));
}

TEST(CauseFrom, IsTheOppositeOfDescribe) {
    for (const Cause cause : {Cause::NotEnoughData, Cause::Healthy, Cause::LocalConnection, Cause::ThisDevice,
                              Cause::HomeNetwork, Cause::InternetProvider})
        EXPECT_EQ(cause_from(describe(cause)), cause);
    EXPECT_FALSE(cause_from("aliens"));
}
