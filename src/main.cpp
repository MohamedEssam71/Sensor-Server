#include <pthread.h>

#include <csignal>
#include <cstdio>
#include <exception>
#include <string>

#include "server.hpp"

// Usage: sensor_server [port] [workers]
int main(int argc, char** argv) {
    // Block the signals before any thread starts (threads inherit the mask),
    // then wait for them here. No signal handler or global flag is needed.
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    try {
        ServerConfig config;
        if (argc > 1) {
            const int port = std::stoi(argv[1]);
            if (port < 0 || port > 65535) throw std::out_of_range("port");
            config.port = static_cast<std::uint16_t>(port);
        }
        if (argc > 2) config.workers = std::stoi(argv[2]);

        Server server(config);
        std::printf("Listening on 127.0.0.1:%u\n", static_cast<unsigned>(server.port()));
        std::fflush(stdout);
        int received = 0;
        sigwait(&signals, &received);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
