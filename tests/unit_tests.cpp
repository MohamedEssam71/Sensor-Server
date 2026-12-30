#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "protocol.hpp"
#include "queue.hpp"
#include "store.hpp"

using namespace std::chrono_literals;

TEST(Parser, AcceptsValidCommands) {
    const auto data = parseCommand("DATA 7 -3.5\r");
    ASSERT_TRUE(data);
    EXPECT_EQ(data->type, CommandType::Data);
    EXPECT_EQ(data->machine, 7);
    EXPECT_DOUBLE_EQ(data->temperature, -3.5);
    const auto get = parseCommand("GET 7");
    ASSERT_TRUE(get);
    EXPECT_EQ(get->type, CommandType::Get);
}

TEST(Parser, RejectsInvalidCommands) {
    for (const char* line : {"", "GET", "DATA 1", "PUT 1", "GET -1", "GET 10000", "GET 1abc",
                             "DATA 1.5", "DATA 1 nan", "DATA 1 inf", "DATA 1 20 x",
                             "DATA 1 20x", "GET 99999999999999999999"})
        EXPECT_FALSE(parseCommand(line)) << line;
}

TEST(Queue, RejectsZeroCapacity) { EXPECT_THROW(BlockingQueue<int>(0), std::invalid_argument); }

TEST(Queue, DrainsAfterCloseAndRefusesPush) {
    BlockingQueue<int> q(4);
    q.push(1);
    q.push(2);
    q.close();
    EXPECT_FALSE(q.push(3));
    EXPECT_EQ(q.pop(), 1);
    EXPECT_EQ(q.pop(), 2);
    EXPECT_FALSE(q.pop());
}

TEST(Queue, CloseWakesBlockedProducer) {
    BlockingQueue<int> q(1);
    q.push(1);
    std::atomic<int> result{-1};
    std::jthread producer([&] { result = q.push(2); });
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(result, -1);  // still blocked
    q.close();
    producer.join();
    EXPECT_EQ(result, 0);
}

TEST(Queue, CloseWakesBlockedConsumer) {
    BlockingQueue<int> q(1);
    std::jthread consumer([&] { EXPECT_FALSE(q.pop()); });
    std::this_thread::sleep_for(50ms);
    q.close();
}

TEST(Queue, ManyProducersAndConsumersLoseNothing) {
    BlockingQueue<int> q(8);
    std::atomic<long> sum{0};
    std::vector<std::jthread> consumers, producers;
    for (int i = 0; i < 4; ++i)
        consumers.emplace_back([&] {
            while (auto v = q.pop()) sum += *v;
        });
    for (int i = 0; i < 4; ++i)
        producers.emplace_back([&] {
            for (int v = 1; v <= 1000; ++v) q.push(v);
        });
    producers.clear();
    q.close();
    consumers.clear();
    EXPECT_EQ(sum, 4 * 500500L);
}

TEST(Store, IgnoresOutOfOrderReadings) {
    SensorStore s;
    EXPECT_FALSE(s.latest(1));
    s.update({1, 50.0, 2});
    s.update({1, 10.0, 1});
    EXPECT_EQ(s.latest(1), 50.0);
    s.update({1, 60.0, 3});
    EXPECT_EQ(s.latest(1), 60.0);
}

TEST(Store, ConcurrentReadersAndWriters) {
    SensorStore s;
    {
        std::vector<std::jthread> threads;
        for (int t = 0; t < 4; ++t)
            threads.emplace_back([&, t] {
                for (int i = t + 1; i <= 4000; i += 4)
                    s.update({1, static_cast<double>(i), static_cast<std::uint64_t>(i)});
            });
        for (int t = 0; t < 4; ++t)
            threads.emplace_back([&] {
                for (int i = 0; i < 1000; ++i) s.latest(1);
            });
    }
    EXPECT_EQ(s.latest(1), 4000.0);
}
