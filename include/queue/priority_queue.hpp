#pragma once
#include "queue/bounded_queue.hpp"
#include "queue/unbounded_queue.hpp"
#include "types.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <flat_map>
#include <memory>
#include <mutex>

namespace dispatcher::queue {

class PriorityQueue {
    std::array<std::unique_ptr<IQueue>, 2> queues_;  // 0=High, 1=Normal
    mutable std::mutex mtx_;
    std::condition_variable cv_;
    std::atomic<bool> shutdown_{false};

public:
    explicit PriorityQueue(const std::flat_map<TaskPriority, QueueOptions> &config);
    void push(TaskPriority priority, std::function<void()> task);
    std::optional<std::function<void()>> pop();
    void shutdown();
    ~PriorityQueue() = default;
};

}  // namespace dispatcher::queue