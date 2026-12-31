#include "server_link.hpp"

#include <gtest/gtest.h>

#include <chrono>

// Runs on Windows too. Tests with a working server are in monitor_test.cpp.
TEST(ServerLinkTest, GivesUpQuicklyWithoutAServer) {
    const Report report{"pc", std::nullopt, std::nullopt};
    for (const char* host : {"127.0.0.1", "192.0.2.1"}) {  // nothing listens; address does not exist
        ServerLink link(host, "9");
        const auto start = std::chrono::steady_clock::now();
        EXPECT_FALSE(link.exchange(report)) << host;
        EXPECT_FALSE(link.exchange(report)) << host;  // trying again is fine
        EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(4)) << host;
    }
}
