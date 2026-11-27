#include "log.hpp"

#include <atomic>
#include <iostream>
#include <mutex>
#include <stdexcept>

namespace fileserver {
namespace {

std::atomic<int> g_min_level{1};
std::mutex g_log_mutex;

int rank_of(std::string_view level) {
    if (level == "debug") {
        return 0;
    }
    if (level == "info") {
        return 1;
    }
    if (level == "warn") {
        return 2;
    }
    if (level == "error") {
        return 3;
    }
    return -1;
}

void write_log(int rank, const char* severity, std::string_view message) {
    if (rank < g_min_level.load(std::memory_order_relaxed)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_log_mutex);
    std::cerr << '[' << severity << "] " << message << '\n';
}

}  // namespace

bool is_log_level(std::string_view level) {
    return rank_of(level) >= 0;
}

void set_log_level(std::string_view level) {
    const int rank = rank_of(level);
    if (rank < 0) {
        throw std::runtime_error("logging.level must be one of: debug, info, warn, error");
    }
    g_min_level.store(rank, std::memory_order_relaxed);
}

void log_debug(std::string_view message) {
    write_log(0, "debug", message);
}

void log_info(std::string_view message) {
    write_log(1, "info", message);
}

void log_warn(std::string_view message) {
    write_log(2, "warn", message);
}

void log_error(std::string_view message) {
    write_log(3, "error", message);
}

}  // namespace fileserver
