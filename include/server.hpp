#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <list>
#include <stop_token>
#include <thread>
#include <vector>

#include "queue.hpp"
#include "socket.hpp"
#include "store.hpp"

struct ServerConfig {
    std::uint16_t port = 9000;  // 0 = let the OS pick (used by tests)
    int workers = 4;
    std::size_t maxClients = 128;
};

class Server {
public:
    explicit Server(ServerConfig config);  // binds and starts; throws on failure
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    std::uint16_t port() const noexcept { return port_; }
    void stop();  // idempotent

private:
    struct Client {
        std::atomic<bool> done{false};
        std::jthread thread;  // declared last: joins before `done` is destroyed
    };

    void acceptLoop(std::stop_token token);
    void serve(std::stop_token token, Socket client);
    void alertLoop();

    ServerConfig config_;
    Socket listener_;
    std::uint16_t port_ = 0;
    BlockingQueue<Reading> alerts_{1024};
    SensorStore store_;
    std::atomic<std::uint64_t> sequence_{0};
    std::vector<std::jthread> workers_;
    std::list<Client> clients_;  // touched by the accept thread, then by stop()
    std::jthread acceptor_;
};
