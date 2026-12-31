#include "diagnosis.hpp"

#include <gtest/gtest.h>

#include <string>

using std::chrono::milliseconds;

namespace {

void add(Diagnoser& d, const std::string& device, Latency router, Latency internet, int times = 5) {
    for (int i = 0; i < times; ++i) d.add({device, router, internet});
}

const Latency kFast = milliseconds(2);
const Latency kOkInternet = milliseconds(20);
const Latency kSlow = milliseconds(180);
const Latency kNoReply = std::nullopt;

}  // namespace

TEST(Diagnosis, WaitsForEnoughData) {
    Diagnoser d;
    EXPECT_EQ(d.diagnose("pc"), Cause::NotEnoughData);
    add(d, "pc", kSlow, kSlow, 4);
    EXPECT_EQ(d.diagnose("pc"), Cause::NotEnoughData);
}

TEST(Diagnosis, HealthyWhenEverythingIsFast) {
    Diagnoser d;
    add(d, "pc", kFast, kOkInternet);
    EXPECT_EQ(d.diagnose("pc"), Cause::Healthy);
}

TEST(Diagnosis, IgnoresShortBlipsButNoticesRepeatedLag) {
    Diagnoser d;
    add(d, "pc", kFast, kOkInternet);
    add(d, "pc", kFast, kSlow, 2);
    EXPECT_EQ(d.diagnose("pc"), Cause::Healthy);
    add(d, "pc", kFast, kSlow, 1);
    EXPECT_EQ(d.diagnose("pc"), Cause::InternetProvider);
}

TEST(Diagnosis, RecoversWhenLagEnds) {
    Diagnoser d;
    add(d, "pc", kFast, kSlow);
    add(d, "pc", kFast, kOkInternet, 3);
    EXPECT_EQ(d.diagnose("pc"), Cause::Healthy);
}

TEST(Diagnosis, ProviderWhenEveryoneIsSlowBeyondTheRouter) {
    Diagnoser d;
    add(d, "pc", kFast, kNoReply);
    add(d, "laptop", kFast, kSlow);
    EXPECT_EQ(d.diagnose("pc"), Cause::InternetProvider);
    EXPECT_EQ(d.diagnose("laptop"), Cause::InternetProvider);
}

TEST(Diagnosis, ThisDeviceWhenOthersAreFine) {
    Diagnoser d;
    add(d, "laptop", kSlow, kSlow);
    add(d, "pc", kFast, kOkInternet);
    EXPECT_EQ(d.diagnose("laptop"), Cause::ThisDevice);
    EXPECT_EQ(d.diagnose("pc"), Cause::Healthy);
}

TEST(Diagnosis, ThisDeviceWhenOnlyItsInternetIsSlow) {
    Diagnoser d;
    add(d, "laptop", kFast, kSlow);
    add(d, "pc", kFast, kOkInternet);
    EXPECT_EQ(d.diagnose("laptop"), Cause::ThisDevice);
}

TEST(Diagnosis, HomeNetworkWhenEveryoneIsSlowToTheRouter) {
    Diagnoser d;
    add(d, "pc", kSlow, kSlow);
    add(d, "laptop", kNoReply, kNoReply);
    EXPECT_EQ(d.diagnose("pc"), Cause::HomeNetwork);
}

TEST(Diagnosis, OneComputerAloneCannotSeparateItselfFromTheRouter) {
    Diagnoser d;
    add(d, "pc", kSlow, kSlow);
    EXPECT_EQ(d.diagnose("pc"), Cause::LocalConnection);
}

TEST(Diagnosis, ForgetsDisconnectedComputers) {
    Diagnoser d;
    add(d, "laptop", kFast, kSlow);
    add(d, "pc", kFast, kOkInternet);
    d.remove("pc");
    EXPECT_EQ(d.diagnose("laptop"), Cause::InternetProvider);
}
