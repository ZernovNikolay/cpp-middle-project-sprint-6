#pragma once

#include <flat_map>
#include <functional>
#include <memory>


#include "queue/priority_queue.hpp"
#include "thread_pool/thread_pool.hpp"
#include "types.hpp"

namespace dispatcher {

class TaskDispatcher {
    std::shared_ptr<queue::PriorityQueue> queue_;
    std::unique_ptr<thread_pool::ThreadPool> thread_pool_;

public:
    explicit TaskDispatcher(size_t thread_count,
                            std::flat_map<TaskPriority, queue::QueueOptions> config = {
                                {TaskPriority::High, {true, 1000}}, {TaskPriority::Normal, {false, std::nullopt}}});

    void schedule(TaskPriority priority, std::function<void()> task);
    ~TaskDispatcher() = default;
};

}  // namespace dispatcher