#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

// A fixed team of worker threads that take jobs from a shared queue.
class ThreadPool {
public:
    explicit ThreadPool(std::size_t workers);
    ~ThreadPool();  // same as shutdown()

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Adds a job. Returns false if the pool is already shutting down.
    bool submit(std::function<void()> job);

    // Finishes every job already in the queue, then ends all workers.
    // Calling it twice is fine.
    void shutdown();

private:
    void worker_loop();

    std::mutex mutex_;                       // protects jobs_ and stopping_
    std::condition_variable job_available_;  // wakes up sleeping workers
    std::queue<std::function<void()>> jobs_;
    bool stopping_ = false;
    std::vector<std::thread> workers_;
};
