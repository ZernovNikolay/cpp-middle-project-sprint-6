#include "queue/bounded_queue.hpp"

namespace dispatcher::queue {

BoundedQueue::BoundedQueue(int capacity) : capacity_(capacity > 0 ? capacity : 1) {}

void BoundedQueue::push(std::function<void()> task) {
    std::unique_lock lock(mtx_);
    not_full_.wait(lock, [this] { return queue_.size() < capacity_ || closed_; });
    if (closed_)
        return;
    queue_.push(std::move(task));
    not_empty_.notify_one();
}

std::optional<std::function<void()>> BoundedQueue::try_pop() {
    std::unique_lock lock(mtx_);
    if (queue_.empty())
        return std::nullopt;
    auto task = std::move(queue_.front());
    queue_.pop();
    not_full_.notify_one();
    return task;
}

BoundedQueue::~BoundedQueue() {
    {
        std::lock_guard lock(mtx_);
        closed_ = true;
    }
    not_empty_.notify_all();
    not_full_.notify_all();
}

}  // namespace dispatcher::queue