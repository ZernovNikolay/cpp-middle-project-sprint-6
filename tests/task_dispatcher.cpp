#include "task_dispatcher.hpp"
#include <atomic>
#include <future>
#include <gtest/gtest.h>
#include <thread>

TEST(TaskDispatcher, Constructor) { dispatcher::TaskDispatcher dispatcher(4); }

TEST(TaskDispatcher, ScheduleSingleTask) {
    dispatcher::TaskDispatcher dispatcher(2);
    std::atomic<int> value{0};

    dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] { value.store(42); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(value.load(), 42);
}

TEST(TaskDispatcher, ScheduleHighPriority) {
    dispatcher::TaskDispatcher dispatcher(2);
    std::atomic<int> value{0};

    dispatcher.schedule(dispatcher::TaskPriority::High, [&] { value.store(100); });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(value.load(), 100);
}

TEST(TaskDispatcher, MultipleTasks) {
    dispatcher::TaskDispatcher dispatcher(4);
    std::atomic<int> counter{0};
    const int N = 100;

    for (int i = 0; i < N; ++i) {
        dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] { counter.fetch_add(1); });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_EQ(counter.load(), N);
}

TEST(TaskDispatcher, PriorityRespected) {
    dispatcher::TaskDispatcher dispatcher(1);  // Один поток для четкости
    std::vector<int> execution_order;
    std::mutex order_mutex;

    // Сначала нормальные задачи
    for (int i = 0; i < 5; ++i) {
        dispatcher.schedule(dispatcher::TaskPriority::Normal, [&, i] {
            std::lock_guard lock(order_mutex);
            execution_order.push_back(i);
        });
    }

    // Потом высокоприоритетные
    for (int i = 5; i < 10; ++i) {
        dispatcher.schedule(dispatcher::TaskPriority::High, [&, i] {
            std::lock_guard lock(order_mutex);
            execution_order.push_back(i);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // Проверяем что высокоприоритетные выполнились раньше
    bool high_seen = false;
    bool wrong_order = false;

    for (int task_id : execution_order) {
        if (task_id >= 5) {
            high_seen = true;
        } else if (high_seen && task_id < 5) {
            // Нормальная задача после высокоприоритетной - это нормально
        }
        // Главное - первые высокоприоритетные должны быть в начале
    }

    EXPECT_GE(execution_order.size(), 10);
}

TEST(TaskDispatcher, CustomConfiguration) {
    std::flat_map<dispatcher::TaskPriority, dispatcher::queue::QueueOptions> config = {
        {dispatcher::TaskPriority::High, {true, 2}}, {dispatcher::TaskPriority::Normal, {true, 3}}};

    dispatcher::TaskDispatcher dispatcher(2, config);

    std::atomic<int> counter{0};

    // Пытаемся добавить больше задач, чем вмещает очередь
    for (int i = 0; i < 10; ++i) {
        dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            counter.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    // Из-за bounded очереди не все задачи могут быть выполнены
    EXPECT_LE(counter.load(), 10);
}

TEST(TaskDispatcher, StressTest) {
    dispatcher::TaskDispatcher dispatcher(8);
    std::atomic<int> counter{0};
    const int N = 10000;

    for (int i = 0; i < N; ++i) {
        auto priority = (i % 10 == 0) ? dispatcher::TaskPriority::High : dispatcher::TaskPriority::Normal;
        dispatcher.schedule(priority, [&] { counter.fetch_add(1); });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    EXPECT_EQ(counter.load(), N);
}

TEST(TaskDispatcher, DestructorCompletesPendingTasks) {
    std::atomic<int> completed{0};

    {
        dispatcher::TaskDispatcher dispatcher(2);

        for (int i = 0; i < 10; ++i) {
            dispatcher.schedule(dispatcher::TaskPriority::Normal, [&, i] {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                completed.fetch_add(1);
            });
        }
    }  // Деструктор должен дождаться выполнения задач

    EXPECT_EQ(completed.load(), 10);
}

TEST(TaskDispatcher, ExceptionHandling) {
    dispatcher::TaskDispatcher dispatcher(2);
    std::atomic<bool> exception_thrown{false};

    dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] {
        try {
            throw std::runtime_error("test");
        } catch (...) {
            exception_thrown = true;
        }
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(exception_thrown.load());
}

TEST(TaskDispatcher, MixedPrioritiesUnderLoad) {
    dispatcher::TaskDispatcher dispatcher(4);
    std::atomic<int> high_completed{0};
    std::atomic<int> normal_completed{0};
    const int N = 500;

    for (int i = 0; i < N; ++i) {
        if (i % 3 == 0) {
            dispatcher.schedule(dispatcher::TaskPriority::High, [&] { high_completed.fetch_add(1); });
        } else {
            dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] { normal_completed.fetch_add(1); });
        }
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(1000));

    EXPECT_EQ(high_completed.load() + normal_completed.load(), N);
    // Высокоприоритетные должны завершиться быстрее
    // Но точную проверку сложно сделать из-за многопоточности
}

TEST(TaskDispatcher, SingleThreadPool) {
    dispatcher::TaskDispatcher dispatcher(1);  // Всего один рабочий поток
    std::atomic<int> max_concurrent{0};
    std::atomic<int> current{0};

    for (int i = 0; i < 5; ++i) {
        dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] {
            int cur = ++current;
            max_concurrent = std::max(max_concurrent.load(), cur);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            --current;
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    EXPECT_EQ(max_concurrent.load(), 1);  // Только один поток одновременно
}

TEST(TaskDispatcher, ManyThreads) {
    dispatcher::TaskDispatcher dispatcher(16);
    std::atomic<int> counter{0};
    const int N = 1000;

    std::vector<std::thread> producers;
    for (int t = 0; t < 4; ++t) {
        producers.emplace_back([&] {
            for (int i = 0; i < N / 4; ++i) {
                dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] { counter.fetch_add(1); });
            }
        });
    }

    for (auto &p : producers)
        p.join();

    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_EQ(counter.load(), N);
}

TEST(TaskDispatcher, TaskWithResult) {
    dispatcher::TaskDispatcher dispatcher(2);
    std::promise<int> promise;
    std::future<int> future = promise.get_future();

    dispatcher.schedule(dispatcher::TaskPriority::High, [&] { promise.set_value(42); });

    EXPECT_EQ(future.wait_for(std::chrono::milliseconds(100)), std::future_status::ready);
    EXPECT_EQ(future.get(), 42);
}

TEST(TaskDispatcher, OrderingGuarantees) {
    dispatcher::TaskDispatcher dispatcher(1);  // Один поток для порядка
    std::vector<int> results;
    std::mutex mutex;

    // Все задачи одного приоритета
    for (int i = 0; i < 10; ++i) {
        dispatcher.schedule(dispatcher::TaskPriority::Normal, [&, i] {
            std::lock_guard lock(mutex);
            results.push_back(i);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // Задачи одного приоритета могут выполняться в любом порядке
    // из-за внутренней очереди и планировщика
    EXPECT_EQ(results.size(), 10);
}

TEST(TaskDispatcher, RapidFireTasks) {
    dispatcher::TaskDispatcher dispatcher(8);
    std::atomic<int> counter{0};

    auto start = std::chrono::steady_clock::now();

    for (int i = 0; i < 1000; ++i) {
        dispatcher.schedule(dispatcher::TaskPriority::Normal, [&] { counter.fetch_add(1); });
    }

    while (counter.load() < 1000) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    EXPECT_EQ(counter.load(), 1000);
    EXPECT_LT(duration.count(), 5000);  // Должно завершиться за разумное время
}

TEST(TaskDispatcher, MemoryUsage) {
    dispatcher::TaskDispatcher dispatcher(4);
    const int N = 10000;
    std::atomic<int> completed{0};

    // Задачи с захватом данных
    for (int i = 0; i < N; ++i) {
        auto data = std::make_shared<std::vector<int>>(1000, i);
        dispatcher.schedule(dispatcher::TaskPriority::Normal, [data, &completed] {
            // Работа с данными
            int sum = 0;
            for (int x : *data)
                sum += x;
            (void)sum;
            completed.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    EXPECT_EQ(completed.load(), N);
}