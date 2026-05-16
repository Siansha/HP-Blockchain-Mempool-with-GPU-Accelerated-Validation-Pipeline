#include "../include/thread_pool.h"
#include <iostream>

namespace mempool {

ThreadPool::ThreadPool(uint32_t num_threads_) : num_threads(num_threads_) {
    for (uint32_t i = 0; i < num_threads; ++i) {
        workers.emplace_back([this] { worker_loop(); });
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
}

void ThreadPool::wait_all() {
    std::unique_lock<std::mutex> lock(queue_mutex);
    condition.wait(lock, [this] { return task_queue.empty(); });
}

void ThreadPool::shutdown() {
    {
        std::unique_lock<std::mutex> lock(queue_mutex);
        shutdown_flag = true;
    }
    condition.notify_all();

    for (auto& worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    workers.clear();
}

void ThreadPool::worker_loop() {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            condition.wait(lock, [this] { return !task_queue.empty() || shutdown_flag; });

            if (shutdown_flag && task_queue.empty()) {
                break;
            }

            if (!task_queue.empty()) {
                task = std::move(task_queue.front());
                task_queue.pop();
            }
        }

        if (task) {
            task();
        }
    }
}

}  // namespace mempool
