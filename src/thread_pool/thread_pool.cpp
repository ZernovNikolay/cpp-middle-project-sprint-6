#include "thread_pool/thread_pool.hpp"
#include "logger.hpp"

namespace dispatcher::thread_pool {

void ThreadPool::worker() {
    while (true) {
        if (auto task = queue_->pop()) {
            try {
                (*task)();
            } catch (const std::exception &e) {
                Logger::Get().Log("Task error: " + std::string(e.what()));
            } catch (...) {
                Logger::Get().Log("Unknown task error");
            }
        } else {
            break;
        }
    }
}

ThreadPool::ThreadPool(std::shared_ptr<queue::PriorityQueue> queue, size_t num_threads) : queue_(std::move(queue)) {
    workers_.reserve(num_threads);
    for (size_t i = 0; i < num_threads; ++i) {
        workers_.emplace_back(&ThreadPool::worker, this);
    }
}

ThreadPool::~ThreadPool() {
    queue_->shutdown();
    for (auto &worker : workers_) {
        if (worker.joinable())
            worker.join();
    }
}

}  // namespace dispatcher::thread_pool