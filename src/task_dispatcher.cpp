#include "task_dispatcher.hpp"

namespace dispatcher {

TaskDispatcher::TaskDispatcher(size_t thread_count, std::flat_map<TaskPriority, queue::QueueOptions> config) {
    queue_ = std::make_shared<queue::PriorityQueue>(config);
    thread_pool_ = std::make_unique<thread_pool::ThreadPool>(queue_, thread_count);
}

void TaskDispatcher::schedule(TaskPriority priority, std::function<void()> task) {
    queue_->push(priority, std::move(task));
}

}  // namespace dispatcher