#include "queue/bounded_queue.hpp"
#include <atomic>
#include <gtest/gtest.h>
#include <thread>

TEST(BoundedQueue, Constructor) { dispatcher::queue::BoundedQueue queue(5); }

TEST(BoundedQueue, PushPopSingleThread) {
    dispatcher::queue::BoundedQueue queue(5);
    int value = 0;
    queue.push([&value] { value = 42; });
    auto task = queue.try_pop();
    ASSERT_TRUE(task.has_value());
    (*task)();
    EXPECT_EQ(value, 42);
}

TEST(BoundedQueue, TryPopEmpty) {
    dispatcher::queue::BoundedQueue queue(5);
    auto task = queue.try_pop();
    EXPECT_FALSE(task.has_value());
}

TEST(BoundedQueue, CapacityLimitBlocks) {
    dispatcher::queue::BoundedQueue queue(2);
    std::atomic<int> counter{0};
    std::atomic<bool> third_task_pushed{false};

    // Сначала заполняем очередь
    queue.push([&counter] { counter.fetch_add(1); });
    queue.push([&counter] { counter.fetch_add(1); });

    std::thread pusher([&] {
        // Эта попытка должна заблокироваться
        queue.push([&counter] { counter.fetch_add(1); });
        third_task_pushed = true;
    });

    // Даем время потоку запуститься и заблокироваться
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(third_task_pushed.load());

    // Освобождаем место
    auto task = queue.try_pop();
    ASSERT_TRUE(task.has_value());
    (*task)();

    // Ждем завершения pusher
    pusher.join();
    EXPECT_TRUE(third_task_pushed.load());

    // Извлекаем оставшиеся задачи
    int popped = 1;  // одна уже извлечена
    while (auto t = queue.try_pop()) {
        (*t)();
        ++popped;
    }
    EXPECT_EQ(popped, 3);  // всего должно быть 3 задачи
    EXPECT_EQ(counter.load(), 3);
}

TEST(BoundedQueue, CapacityLimit) {
    dispatcher::queue::BoundedQueue queue(2);
    std::atomic<int> counter{0};
    std::atomic<bool> producer_done{false};

    std::thread producer([&] {
        // Только 2 задачи, чтобы не блокироваться
        queue.push([&counter] { counter.fetch_add(1); });
        queue.push([&counter] { counter.fetch_add(1); });
        producer_done = true;
    });

    producer.join();
    EXPECT_TRUE(producer_done.load());

    int popped = 0;
    while (auto task = queue.try_pop()) {
        (*task)();
        ++popped;
    }
    EXPECT_EQ(counter.load(), popped);
    EXPECT_EQ(popped, 2);
}

TEST(BoundedQueue, MultiProducerConsumer) {
    dispatcher::queue::BoundedQueue queue(10);
    std::atomic<int> counter{0};
    const int N = 100;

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

TEST(BoundedQueue, PushBlocksWhenFull) {
    dispatcher::queue::BoundedQueue queue(1);
    std::atomic<bool> task1_executed{false};
    std::atomic<bool> task2_pushed{false};

    // Заполняем очередь
    queue.push([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        task1_executed = true;
    });

    std::thread pusher([&] {
        // Этот push должен заблокироваться, пока первая задача не будет извлечена
        queue.push([&] { task2_pushed = true; });
    });

    // Даем время pusher'у запуститься и заблокироваться
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(task1_executed.load());  // Первая задача еще не завершена
    EXPECT_FALSE(task2_pushed.load());    // Вторая задача еще не добавлена

    // Извлекаем и выполняем первую задачу
    auto task = queue.try_pop();
    ASSERT_TRUE(task.has_value());
    (*task)();
    EXPECT_TRUE(task1_executed.load());

    // Теперь pusher должен разблокироваться
    pusher.join();

    // Проверяем, что вторая задача добавилась
    auto task2 = queue.try_pop();
    ASSERT_TRUE(task2.has_value());
    (*task2)();
    EXPECT_TRUE(task2_pushed.load());
}

TEST(BoundedQueue, DestructorWakesThreads) {
    std::unique_ptr<dispatcher::queue::BoundedQueue> queue;
    queue = std::make_unique<dispatcher::queue::BoundedQueue>(1);

    std::atomic<bool> thread_finished{false};
    std::thread pusher([&] {
        queue->push([] {});
        queue->push([] {});  // Должен заблокироваться
        thread_finished = true;
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(thread_finished.load());

    queue.reset();  // Деструктор
    pusher.join();
    EXPECT_TRUE(thread_finished.load());
}

TEST(BoundedQueue, OrderPreserved) {
    dispatcher::queue::BoundedQueue queue(10);
    std::vector<int> results;

    for (int i = 0; i < 5; ++i) {
        queue.push([&results, i] { results.push_back(i); });
    }

    for (int i = 0; i < 5; ++i) {
        auto task = queue.try_pop();
        ASSERT_TRUE(task.has_value());
        (*task)();
    }

    EXPECT_EQ(results, std::vector<int>({0, 1, 2, 3, 4}));
}

TEST(BoundedQueue, ZeroCapacity) {
    dispatcher::queue::BoundedQueue queue(0);  // Должен стать capacity=1
    queue.push([] {});
    EXPECT_TRUE(queue.try_pop().has_value());
}

TEST(BoundedQueue, MoveOnlyTask) {
    dispatcher::queue::BoundedQueue queue(5);
    std::atomic<int> value{0};

    queue.push([&value] { value.store(42); });

    auto task = queue.try_pop();
    ASSERT_TRUE(task.has_value());
    (*task)();
    EXPECT_EQ(value.load(), 42);
}

TEST(BoundedQueue, ConcurrentPushPop) {
    dispatcher::queue::BoundedQueue queue(5);
    std::atomic<int> sum{0};
    const int N = 1000;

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

TEST(BoundedQueue, ShutdownFromMultipleThreads) {
    auto queue = std::make_unique<dispatcher::queue::BoundedQueue>(5);
    std::atomic<int> threads_blocked{0};

    auto worker = [&] {
        threads_blocked.fetch_add(1);
        queue->push([] {});  // Может заблокироваться
        threads_blocked.fetch_sub(1);
    };

    std::vector<std::thread> threads;
    for (int i = 0; i < 10; ++i) {
        threads.emplace_back(worker);
    }

    // Даем потокам запуститься и возможно заблокироваться
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Уничтожаем очередь - деструктор разбудит потоки
    queue.reset();

    // Ждем завершения потоков
    for (auto &t : threads) {
        t.join();
    }

    // После уничтожения очереди все потоки должны были завершиться
    // Но точное значение threads_blocked проверить сложно из-за гонок
}

TEST(BoundedQueue, StressTest) {
    dispatcher::queue::BoundedQueue queue(50);
    std::atomic<int> counter{0};
    const int N = 10000;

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

TEST(BoundedQueue, Lifetime) {
    auto queue = new dispatcher::queue::BoundedQueue(5);

    std::thread t([&] { queue->push([] {}); });
    t.join();

    delete queue;  // Не должно быть deadlock
}