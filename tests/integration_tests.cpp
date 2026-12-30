#include <gtest/gtest.h>

#include <chrono>
#include <thread>
#include <vector>

#include "server.hpp"
#include "test_client.hpp"

using namespace std::chrono_literals;

TEST(ServerTest, GetSeesPrecedingData) {
    Server server({.port = 0});
    TestClient c(server.port());
    for (int i = 0; i < 500; ++i) {
        c.send("DATA " + std::to_string(i) + " 5\nGET " + std::to_string(i) + "\n");
        ASSERT_EQ(c.line(), "OK 5.000000");
    }
}

TEST(ServerTest, HandlesSplitLinesAndErrors) {
    Server server({.port = 0});
    TestClient c(server.port());
    c.send("GE");
    std::this_thread::sleep_for(20ms);
    c.send("T 3\nnonsense\n");
    EXPECT_EQ(c.line(), "NOT_FOUND");
    EXPECT_EQ(c.line(), "ERROR");
}

TEST(ServerTest, DropsOversizedLine) {
    Server server({.port = 0});
    TestClient c(server.port());
    c.send(std::string(400, 'x') + "\n");
    EXPECT_EQ(c.line(), "");
}

TEST(ServerTest, ServesConcurrentClients) {
    Server server({.port = 0});
    std::vector<std::jthread> threads;
    for (int k = 0; k < 16; ++k)
        threads.emplace_back([&, k] {
            TestClient c(server.port());
            for (int i = 0; i < 200; ++i) {
                c.send("DATA " + std::to_string(k) + " 1\nGET " + std::to_string(k) + "\n");
                ASSERT_EQ(c.line(), "OK 1.000000");
            }
        });
}

TEST(ServerTest, StopsWhileClientNeverReads) {
    Server server({.port = 0});
    TestClient c(server.port());
    std::string flood;
    for (int i = 0; i < 1000; ++i) flood += "GET 1\n";
    for (int i = 0; i < 2000 && c.send(flood); ++i) {
    }
    const auto start = std::chrono::steady_clock::now();
    server.stop();
    EXPECT_LT(std::chrono::steady_clock::now() - start, 5s);
}
