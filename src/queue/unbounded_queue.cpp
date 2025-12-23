#include "queue/unbounded_queue.hpp"

namespace dispatcher::queue {

void UnboundedQueue::push(std::function<void()> task) {
    std::lock_guard lock(mtx_);
    if (closed_)
        return;
    queue_.push(std::move(task));
}

std::optional<std::function<void()>> UnboundedQueue::try_pop() {
    std::lock_guard lock(mtx_);
    if (queue_.empty())
        return std::nullopt;
    auto task = std::move(queue_.front());
    queue_.pop();
    return task;
}

UnboundedQueue::~UnboundedQueue() {
    std::lock_guard lock(mtx_);
    closed_ = true;
}

}  // namespace dispatcher::queue