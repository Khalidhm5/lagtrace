#include "thread_pool.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

TEST(ThreadPoolTest, RunsEveryJobExactlyOnce) {
    std::vector<std::atomic<int>> runs(10000);
    {
        ThreadPool pool(4);
        for (auto& count : runs) ASSERT_TRUE(pool.submit([&count] { ++count; }));
    }  // the destructor waits for all jobs
    for (auto& count : runs) ASSERT_EQ(count, 1);
}

// Each job waits for the other, so this only works if both run at once.
TEST(ThreadPoolTest, RunsJobsAtTheSameTime) {
    std::promise<void> a, b;
    std::atomic<int> met{0};
    ThreadPool pool(2);
    ASSERT_TRUE(pool.submit([&] {
        a.set_value();
        if (b.get_future().wait_for(5s) == std::future_status::ready) ++met;
    }));
    ASSERT_TRUE(pool.submit([&] {
        b.set_value();
        if (a.get_future().wait_for(5s) == std::future_status::ready) ++met;
    }));
    pool.shutdown();
    EXPECT_EQ(met, 2);
}

TEST(ThreadPoolTest, AcceptsJobsFromManyThreads) {
    std::atomic<int> count{0};
    ThreadPool pool(4);
    std::vector<std::thread> senders;
    for (int i = 0; i < 8; ++i)
        senders.emplace_back([&] {
            for (int j = 0; j < 1000; ++j) pool.submit([&count] { ++count; });
        });
    for (auto& sender : senders) sender.join();
    pool.shutdown();
    EXPECT_EQ(count, 8000);
}

TEST(ThreadPoolTest, ShutdownFinishesQueuedJobsThenRefusesNewOnes) {
    std::atomic<int> count{0};
    ThreadPool pool(1);
    ASSERT_TRUE(pool.submit([] { std::this_thread::sleep_for(50ms); }));
    for (int i = 0; i < 100; ++i) ASSERT_TRUE(pool.submit([&count] { ++count; }));
    pool.shutdown();
    EXPECT_EQ(count, 100);
    EXPECT_FALSE(pool.submit([&count] { ++count; }));
    pool.shutdown();
    EXPECT_EQ(count, 100);
}

TEST(ThreadPoolTest, AJobThatThrowsDoesNotKillTheWorker) {
    std::atomic<bool> ran{false};
    ThreadPool pool(1);
    ASSERT_TRUE(pool.submit([] { throw std::runtime_error("bad job"); }));
    ASSERT_TRUE(pool.submit([&ran] { ran = true; }));
    pool.shutdown();
    EXPECT_TRUE(ran);
}

TEST(ThreadPoolTest, IdleWorkersStopQuickly) {
    ThreadPool pool(8);
    std::this_thread::sleep_for(20ms);
    pool.shutdown();
    EXPECT_FALSE(pool.submit([] {}));
}
