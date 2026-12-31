#include "ping.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

using namespace std::chrono_literals;

TEST(Ping, ThisComputerAnswersEveryTime) {
    Pinger pinger("127.0.0.1");
    for (int i = 0; i < 100; ++i) {
        const Latency latency = pinger.ping(1000ms);
        ASSERT_TRUE(latency);
        EXPECT_LT(*latency, 1000ms);
    }
}

// 192.0.2.1 is reserved for documentation, so no computer has it.
TEST(Ping, GivesUpAfterTheTimeout) {
    Pinger pinger("192.0.2.1");
    const auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(pinger.ping(200ms));
    EXPECT_LT(std::chrono::steady_clock::now() - start, 1000ms);
}

TEST(Ping, RejectsInvalidAddresses) {
    EXPECT_THROW(Pinger("not-an-address"), std::runtime_error);
    EXPECT_THROW(Pinger("300.1.1.1"), std::runtime_error);
}
