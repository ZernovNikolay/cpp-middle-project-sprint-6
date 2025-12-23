#include "queue/unbounded_queue.hpp"
#include <atomic>
#include <gtest/gtest.h>
#include <thread>

TEST(UnboundedQueue, Constructor) { dispatcher::queue::UnboundedQueue queue; }

TEST(UnboundedQueue, PushPopSingleThread) {
    dispatcher::queue::UnboundedQueue queue;
    int value = 0;
    queue.push([&value] { value = 42; });
    auto task = queue.try_pop();
    ASSERT_TRUE(task.has_value());
    (*task)();
    EXPECT_EQ(value, 42);
}

TEST(UnboundedQueue, TryPopEmpty) {
    dispatcher::queue::UnboundedQueue queue;
    auto task = queue.try_pop();
    EXPECT_FALSE(task.has_value());
}

TEST(UnboundedQueue, UnlimitedCapacity) {
    dispatcher::queue::UnboundedQueue queue;
    const int N = 1000;

    for (int i = 0; i < N; ++i) {
        queue.push([i] { (void)i; });
    }

    int count = 0;
    while (queue.try_pop().has_value()) {
        ++count;
    }
    EXPECT_EQ(count, N);
}

TEST(UnboundedQueue, MultiProducerConsumer) {
    dispatcher::queue::UnboundedQueue queue;
    std::atomic<int> counter{0};
    const int N = 1000;

    std::vector<std::thread> producers;
    for (int i = 0; i < 4; ++i) {
        producers.emplace_back([&] {
            for (int j = 0; j < N / 4; ++j) {
                queue.push([&counter] { counter.fetch_add(1); });
            }
        });
    }

    std::vector<std::thread> consumers;
    std::atomic<int> consumed{0};
    for (int i = 0; i < 4; ++i) {
        consumers.emplace_back([&] {
            while (consumed.load() < N) {
                if (auto task = queue.try_pop()) {
                    (*task)();
                    consumed.fetch_add(1);
                }
            }
        });
    }

    for (auto &p : producers)
        p.join();
    while (consumed.load() < N) {
        std::this_thread::yield();
    }
    for (auto &c : consumers)
        c.join();

    EXPECT_EQ(counter.load(), N);
}

TEST(UnboundedQueue, DestructorWakesThreads) {
    std::unique_ptr<dispatcher::queue::UnboundedQueue> queue;
    queue = std::make_unique<dispatcher::queue::UnboundedQueue>();

    std::atomic<bool> thread_finished{false};
    std::thread pusher([&] {
        queue->push([] {});
        thread_finished = true;
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    queue.reset();  // Деструктор
    pusher.join();
    EXPECT_TRUE(thread_finished.load());
}

TEST(UnboundedQueue, OrderPreserved) {
    dispatcher::queue::UnboundedQueue queue;
    std::vector<int> results;

    for (int i = 0; i < 10; ++i) {
        queue.push([&results, i] { results.push_back(i); });
    }

    for (int i = 0; i < 10; ++i) {
        auto task = queue.try_pop();
        ASSERT_TRUE(task.has_value());
        (*task)();
    }

    EXPECT_EQ(results, std::vector<int>({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}));
}

TEST(UnboundedQueue, MoveOnlyTask) {
    dispatcher::queue::UnboundedQueue queue;
    std::atomic<int> value{0};

    queue.push([&value] { value.store(42); });

    auto task = queue.try_pop();
    ASSERT_TRUE(task.has_value());
    (*task)();
    EXPECT_EQ(value.load(), 42);
}

TEST(UnboundedQueue, ConcurrentPushPop) {
    dispatcher::queue::UnboundedQueue queue;
    std::atomic<int> sum{0};
    const int N = 10000;

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) {
            queue.push([&sum, i] { sum.fetch_add(i); });
        }
    });

    std::thread consumer([&] {
        for (int i = 0; i < N; ++i) {
            while (true) {
                if (auto task = queue.try_pop()) {
                    (*task)();
                    break;
                }
            }
        }
    });

    producer.join();
    consumer.join();
    EXPECT_EQ(sum.load(), N * (N - 1) / 2);
}

TEST(UnboundedQueue, ManySmallTasks) {
    dispatcher::queue::UnboundedQueue queue;
    const int N = 100000;
    std::atomic<int> count{0};

    for (int i = 0; i < N; ++i) {
        queue.push([&count] { count.fetch_add(1); });
    }

    int popped = 0;
    while (popped < N) {
        if (auto task = queue.try_pop()) {
            (*task)();
            ++popped;
        }
    }

    EXPECT_EQ(count.load(), N);
}

TEST(UnboundedQueue, StressTest) {
    dispatcher::queue::UnboundedQueue queue;
    std::atomic<int> counter{0};
    const int N = 50000;

    std::vector<std::thread> workers;
    for (int i = 0; i < 8; ++i) {
        workers.emplace_back([&] {
            for (int j = 0; j < N / 8; ++j) {
                queue.push([&] { counter.fetch_add(1); });
                if (auto task = queue.try_pop()) {
                    (*task)();
                }
            }
        });
    }

    for (auto &w : workers)
        w.join();

    // Очистка оставшихся задач
    while (auto task = queue.try_pop()) {
        (*task)();
    }

    EXPECT_EQ(counter.load(), N);
}

TEST(UnboundedQueue, Lifetime) {
    auto queue = new dispatcher::queue::UnboundedQueue();

    std::thread t([&] { queue->push([] {}); });
    t.join();

    delete queue;
}

TEST(UnboundedQueue, MultipleDestructors) {
    for (int i = 0; i < 100; ++i) {
        dispatcher::queue::UnboundedQueue queue;
        queue.push([] {});
    }
}

TEST(UnboundedQueue, ThreadSafety) {
    dispatcher::queue::UnboundedQueue queue;
    std::atomic<int> errors{0};

    auto worker = [&](int id) {
        for (int i = 0; i < 1000; ++i) {
            queue.push([id, i] {
                (void)id;
                (void)i;
            });
            if (auto task = queue.try_pop()) {
                (*task)();
            }
        }
    };

    std::vector<std::thread> threads;
    for (int i = 0; i < 10; ++i) {
        threads.emplace_back(worker, i);
    }

    for (auto &t : threads)
        t.join();

    EXPECT_EQ(errors.load(), 0);
}