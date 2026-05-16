#pragma once

#include <thread>
#include <queue>
#include <vector>
#include <functional>
#include <mutex>
#include <condition_variable>
#include <memory>

namespace mempool {

/**
 * Simple thread pool for CPU-side work distribution.
 */
class ThreadPool {
public:
    explicit ThreadPool(uint32_t num_threads);
    ~ThreadPool();

    // Submit a task to the pool
    template <typename F>
    void submit(F&& task) {
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            task_queue.emplace(std::forward<F>(task));
        }
        condition.notify_one();
    }

    // Wait for all tasks to complete
    void wait_all();

    // Shutdown the pool gracefully
    void shutdown();

    uint32_t get_num_threads() const { return num_threads; }

private:
    uint32_t num_threads;
    std::vector<std::thread> workers;
    std::queue<std::function<void()>> task_queue;
    std::mutex queue_mutex;
    std::condition_variable condition;
    bool shutdown_flag = false;

    void worker_loop();
};

}  // namespace mempool
