#include "queue/priority_queue.hpp"
#include <atomic>

namespace dispatcher::queue {

PriorityQueue::PriorityQueue(const std::flat_map<TaskPriority, QueueOptions> &config) {
    for (const auto &[prio, opts] : config) {
        size_t idx = static_cast<size_t>(prio);
        if (idx >= queues_.size())
            continue;

        if (opts.bounded) {
            queues_[idx] = std::make_unique<BoundedQueue>(opts.capacity.value_or(1));
        } else {
            queues_[idx] = std::make_unique<UnboundedQueue>();
        }
    }
}

void PriorityQueue::push(TaskPriority priority, std::function<void()> task) {
    size_t idx = static_cast<size_t>(priority);
    if (idx >= queues_.size() || !queues_[idx]) {
        throw std::invalid_argument("Unknown priority or queue not configured");
    }
    queues_[idx]->push(std::move(task));
    cv_.notify_one();
}

std::optional<std::function<void()>> PriorityQueue::pop() {
    std::unique_lock lock(mtx_);

    while (true) {
        // 1. Пытаемся взять задачу (по приоритету)
        for (size_t i = 0; i < queues_.size(); ++i) {
            if (queues_[i]) {
                if (auto task = queues_[i]->try_pop()) {
                    return task;
                }
            }
        }

        // 2. Если задач нет и shutdown - возвращаем nullopt
        if (shutdown_.load()) {
            return std::nullopt;
        }

        // 3. Нет задач, нет shutdown - ждем
        cv_.wait(lock);
    }
}

void PriorityQueue::shutdown() {
    shutdown_.store(true, std::memory_order_release);
    cv_.notify_all();
}

}  // namespace dispatcher::queue