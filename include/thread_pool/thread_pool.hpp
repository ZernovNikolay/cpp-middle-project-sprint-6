#pragma once
#include "queue/priority_queue.hpp"
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

namespace dispatcher::thread_pool {

class ThreadPool {
    std::shared_ptr<queue::PriorityQueue> queue_;
    std::vector<std::thread> workers_;
    std::atomic<bool> stop_{false};

    void worker();

public:
    ThreadPool(std::shared_ptr<queue::PriorityQueue> queue, size_t num_threads);
    ~ThreadPool();
};

}  // namespace dispatcher::thread_pool