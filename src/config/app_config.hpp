#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace fileserver {

struct ServerSettings {
    std::string host;
    unsigned short port = 8080;
    int worker_threads = 4;
    int request_timeout_seconds = 120;
};

struct StorageSettings {
    std::string directory;
    std::int64_t max_file_size_bytes = 104857600;
};

struct DatabaseSettings {
    std::string path;
};

struct PaginationSettings {
    int default_limit = 20;
    int max_limit = 100;
};

struct EncryptionSettings {
    std::string algorithm;
    std::string key_environment_variable;
};

struct LoggingSettings {
    std::string level = "info";
};

struct AppConfig {
    std::string source_path;
    ServerSettings server;
    StorageSettings storage;
    DatabaseSettings database;
    PaginationSettings pagination;
    EncryptionSettings encryption;
    LoggingSettings logging;

    static AppConfig load(const std::filesystem::path& path);
};

}  // namespace fileserver
