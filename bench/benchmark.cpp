#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "server.hpp"
#include "test_client.hpp"

// In-process load test. One round trip = one DATA followed by one GET.
// Usage: sensor_bench [total_round_trips]
int main(int argc, char** argv) {
    using Clock = std::chrono::steady_clock;
    const int total = argc > 1 ? std::stoi(argv[1]) : 64000;
    std::puts("| workers | clients | commands/s | avg us | p99 us |");
    std::puts("|---|---|---|---|---|");
    for (int workers : {1, 2, 4, 8}) {
        for (int clients : {1, 8, 64}) {
            Server server({.port = 0, .workers = workers});
            const int each = total / clients;
            std::vector<std::vector<double>> samples(static_cast<std::size_t>(clients));
            const auto begin = Clock::now();
            {
                std::vector<std::jthread> threads;
                for (int k = 0; k < clients; ++k)
                    threads.emplace_back([&, k] {
                        TestClient c(server.port());
                        const std::string id = std::to_string(k);
                        const std::string request = "DATA " + id + " 20\nGET " + id + "\n";
                        for (int i = 0; i < each; ++i) {
                            const auto t0 = Clock::now();
                            if (!c.send(request) || c.line().empty()) return;
                            samples[static_cast<std::size_t>(k)].push_back(
                                std::chrono::duration<double, std::micro>(Clock::now() - t0).count());
                        }
                    });
            }
            const double seconds = std::chrono::duration<double>(Clock::now() - begin).count();
            std::vector<double> all;
            for (const auto& s : samples) all.insert(all.end(), s.begin(), s.end());
            if (all.size() != static_cast<std::size_t>(each) * static_cast<std::size_t>(clients)) {
                std::fputs("benchmark failed: missing replies\n", stderr);
                return 1;
            }
            std::sort(all.begin(), all.end());
            double sum = 0;
            for (double v : all) sum += v;
            const double n = static_cast<double>(all.size());
            std::printf("| %d | %d | %.0f | %.1f | %.1f |\n", workers, clients, 2 * n / seconds,
                        sum / n, all[all.size() * 99 / 100]);
        }
    }
}
