#include "queue/priority_queue.hpp"
#include <atomic>
#include <gtest/gtest.h>
#include <thread>

TEST(PriorityQueue, Constructor) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);
}

TEST(PriorityQueue, PushPopHighPriority) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    int value = 0;
    queue.push(dispatcher::TaskPriority::High, [&] { value = 42; });

    auto task = queue.pop();
    ASSERT_TRUE(task.has_value());
    (*task)();
    EXPECT_EQ(value, 42);
}

TEST(PriorityQueue, PushPopNormalPriority) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    int value = 0;
    queue.push(dispatcher::TaskPriority::Normal, [&] { value = 42; });

    auto task = queue.pop();
    ASSERT_TRUE(task.has_value());
    (*task)();
    EXPECT_EQ(value, 42);
}

TEST(PriorityQueue, HighPriorityFirst) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::vector<int> order;

    queue.push(dispatcher::TaskPriority::Normal, [&] { order.push_back(1); });
    queue.push(dispatcher::TaskPriority::High, [&] { order.push_back(2); });
    queue.push(dispatcher::TaskPriority::Normal, [&] { order.push_back(3); });
    queue.push(dispatcher::TaskPriority::High, [&] { order.push_back(4); });

    for (int i = 0; i < 4; ++i) {
        auto task = queue.pop();
        ASSERT_TRUE(task.has_value());
        (*task)();
    }

    EXPECT_EQ(order, std::vector<int>({2, 4, 1, 3}));
}

TEST(PriorityQueue, PopBlocksWhenEmpty) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::atomic<bool> task_popped{false};
    std::thread consumer([&] {
        auto task = queue.pop();
        task_popped = true;
        ASSERT_TRUE(task.has_value());
        (*task)();
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(task_popped.load());

    queue.push(dispatcher::TaskPriority::Normal, [] {});
    consumer.join();
    EXPECT_TRUE(task_popped.load());
}

TEST(PriorityQueue, ShutdownReturnsNullopt) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::thread consumer([&] {
        auto task = queue.pop();
        EXPECT_FALSE(task.has_value());
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    queue.shutdown();
    consumer.join();
}

TEST(PriorityQueue, ShutdownWithPendingTasks) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::atomic<int> counter{0};

    queue.push(dispatcher::TaskPriority::High, [&] { counter.fetch_add(1); });
    queue.push(dispatcher::TaskPriority::Normal, [&] { counter.fetch_add(1); });

    queue.shutdown();

    int popped = 0;
    while (auto task = queue.pop()) {
        (*task)();
        ++popped;
    }

    EXPECT_EQ(popped, 2);
    EXPECT_EQ(counter.load(), 2);
}

TEST(PriorityQueue, MultiProducerConsumer) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 10}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::atomic<int> high_counter{0};
    std::atomic<int> normal_counter{0};
    const int N = 100;

    std::atomic<int> total_popped{0};
    std::atomic<bool> stop_consume{false};

    std::vector<std::thread> consumers;
    for (int i = 0; i < 2; ++i) {
        consumers.emplace_back([&] {
            while (true) {
                auto task = queue.pop();  // pop() вернёт nullopt после shutdown и пустых очередей
                if (task.has_value()) {
                    (*task)();
                    total_popped.fetch_add(1);
                } else if (stop_consume.load()) {
                    return;
                }
            }
        });
    }

    std::vector<std::thread> producers;
    for (int i = 0; i < 4; ++i) {
        producers.emplace_back([&] {
            for (int j = 0; j < N / 4; ++j) {
                if (j % 2 == 0) {
                    queue.push(dispatcher::TaskPriority::High, [&] { high_counter.fetch_add(1); });
                } else {
                    queue.push(dispatcher::TaskPriority::Normal, [&] { normal_counter.fetch_add(1); });
                }
            }
        });
    }

    for (auto &p : producers)
        p.join();
    queue.shutdown();
    stop_consume.store(true, std::memory_order_release);
    for (auto &c : consumers)
        c.join();

    EXPECT_EQ(high_counter.load() + normal_counter.load(), N);
}

TEST(PriorityQueue, PriorityRespectedUnderLoad) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 1000}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::atomic<int> last_executed{0};
    std::atomic<int> high_executed{0};

    // Сначала много нормальных задач
    for (int i = 1; i <= 100; ++i) {
        queue.push(dispatcher::TaskPriority::Normal, [&, i] { last_executed = i; });
    }

    // Потом одна высокоприоритетная
    queue.push(dispatcher::TaskPriority::High, [&] {
        high_executed = 1;
        last_executed = 999;
    });

    std::thread consumer([&] {
        for (int i = 0; i < 101; ++i) {
            auto task = queue.pop();
            ASSERT_TRUE(task.has_value());
            (*task)();
        }
    });

    consumer.join();

    EXPECT_EQ(high_executed.load(), 1);
    // Последняя выполненная задача должна быть из нормальных,
    // так как высокоприоритетная выполнилась раньше
    EXPECT_NE(last_executed.load(), 999);
}

TEST(PriorityQueue, OnlyHighPriorityConfigured) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    EXPECT_THROW(queue.push(dispatcher::TaskPriority::Normal, [] {}), std::invalid_argument);

    queue.push(dispatcher::TaskPriority::High, [] {});
    auto task = queue.pop();
    EXPECT_TRUE(task.has_value());
}

TEST(PriorityQueue, OnlyNormalPriorityConfigured) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::Normal, {true, 10}}};
    dispatcher::queue::PriorityQueue queue(config);

    EXPECT_THROW(queue.push(dispatcher::TaskPriority::High, [] {}), std::invalid_argument);

    queue.push(dispatcher::TaskPriority::Normal, [] {});
    auto task = queue.pop();
    EXPECT_TRUE(task.has_value());
}

TEST(PriorityQueue, BothQueuesBounded) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 3}}, {dispatcher::TaskPriority::Normal, {true, 5}}};
    dispatcher::queue::PriorityQueue queue(config);

    // Заполняем нормальную очередь
    for (int i = 0; i < 5; ++i) {
        queue.push(dispatcher::TaskPriority::Normal, [] {});
    }

    // Попытка добавить ещё одну должна заблокироваться
    std::atomic<bool> pushed{false};
    std::thread pusher([&] {
        queue.push(dispatcher::TaskPriority::Normal, [] {});
        pushed = true;
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(pushed.load());

    // Освобождаем место
    auto task = queue.pop();
    pusher.join();
    EXPECT_TRUE(pushed.load());
}

TEST(PriorityQueue, StressTest) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 100}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::atomic<int> total_tasks{0};
    const int N = 10000;

    std::vector<std::thread> producers;
    for (int i = 0; i < 8; ++i) {
        producers.emplace_back([&] {
            for (int j = 0; j < N / 8; ++j) {
                auto priority = (j % 5 == 0) ? dispatcher::TaskPriority::High : dispatcher::TaskPriority::Normal;
                queue.push(priority, [&] { total_tasks.fetch_add(1); });
            }
        });
    }

    std::atomic<int> consumed{0};
    auto consumer = [&] {
        while (consumed.load() < N) {
            if (auto task = queue.pop()) {
                (*task)();
                consumed.fetch_add(1);
            }
        }
    };

    std::vector<std::thread> consumers;
    for (int i = 0; i < 4; ++i) {
        consumers.emplace_back(consumer);
    }

    for (auto &p : producers)
        p.join();
    while (consumed.load() < N) {
        std::this_thread::yield();
    }
    queue.shutdown();
    for (auto &c : consumers)
        c.join();

    EXPECT_EQ(total_tasks.load(), N);
}

TEST(PriorityQueue, ExceptionInTask) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    queue.push(dispatcher::TaskPriority::High, [] { throw std::runtime_error("test"); });

    auto task = queue.pop();
    ASSERT_TRUE(task.has_value());
    EXPECT_THROW((*task)(), std::runtime_error);
}

TEST(PriorityQueue, ShutdownFromMultipleThreads) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 5}}, {dispatcher::TaskPriority::Normal, {false, std::nullopt}}};
    dispatcher::queue::PriorityQueue queue(config);

    std::vector<std::thread> consumers;
    std::atomic<int> nullopts_received{0};

    for (int i = 0; i < 10; ++i) {
        consumers.emplace_back([&] {
            while (true) {
                auto task = queue.pop();
                if (!task.has_value()) {
                    nullopts_received.fetch_add(1);
                    break;
                }
                (*task)();
            }
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    queue.shutdown();

    for (auto &c : consumers)
        c.join();

    EXPECT_EQ(nullopts_received.load(), 10);
}