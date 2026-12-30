#pragma once
#include <cstdint>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <unordered_map>

struct Reading {
    int machine;
    double temperature;
    std::uint64_t sequence;  // arrival order
};

// Latest reading per machine. Many readers or one writer at a time.
class SensorStore {
public:
    // Workers run in parallel, so an older reading may arrive late: ignore it.
    void update(const Reading& r) {
        std::unique_lock lock(mutex_);
        auto [it, inserted] = latest_.try_emplace(r.machine, r);
        if (!inserted && r.sequence > it->second.sequence) it->second = r;
    }

    std::optional<double> latest(int machine) const {
        std::shared_lock lock(mutex_);
        auto it = latest_.find(machine);
        if (it == latest_.end()) return std::nullopt;
        return it->second.temperature;
    }

private:
    mutable std::shared_mutex mutex_;
    std::unordered_map<int, Reading> latest_;
};
