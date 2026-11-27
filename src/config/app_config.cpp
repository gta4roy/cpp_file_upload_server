#include "config/app_config.hpp"

#include "log.hpp"

#include <boost/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>

namespace fileserver {
namespace {

const boost::json::object& expect_object(const boost::json::value& value, const std::string& name) {
    if (!value.is_object()) {
        throw std::runtime_error(name + " must be a JSON object");
    }
    return value.as_object();
}

const boost::json::value& require_field(const boost::json::object& object, const char* key, const std::string& prefix) {
    const auto it = object.find(key);
    if (it == object.end()) {
        throw std::runtime_error("Missing config field " + prefix + key);
    }
    return it->value();
}

std::string require_string(const boost::json::object& object, const char* key, const std::string& prefix) {
    const auto& value = require_field(object, key, prefix);
    if (!value.is_string()) {
        throw std::runtime_error("Config field " + prefix + key + " must be a string");
    }
    std::string text(value.as_string().c_str());
    if (text.empty()) {
        throw std::runtime_error("Config field " + prefix + key + " must not be empty");
    }
    return text;
}

std::int64_t require_int(const boost::json::object& object, const char* key, const std::string& prefix) {
    const auto& value = require_field(object, key, prefix);
    if (value.is_int64()) {
        return value.as_int64();
    }
    if (value.is_uint64()) {
        const auto number = value.as_uint64();
        if (number > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            throw std::runtime_error("Config field " + prefix + key + " is too large");
        }
        return static_cast<std::int64_t>(number);
    }
    throw std::runtime_error("Config field " + prefix + key + " must be an integer");
}

bool is_env_name(const std::string& name) {
    if (name.empty()) {
        return false;
    }
    const unsigned char first = static_cast<unsigned char>(name.front());
    if (!(std::isalpha(first) || first == '_')) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '_';
    });
}

std::filesystem::path path_base(const std::filesystem::path& config_file) {
    const auto directory = std::filesystem::absolute(config_file).parent_path();
    if (directory.filename() == "config") {
        return directory.parent_path();
    }
    return directory;
}

std::string resolve_path(const std::filesystem::path& base, const std::string& value) {
    const std::filesystem::path path(value);
    if (path.is_absolute()) {
        return path.lexically_normal().string();
    }
    return (base / path).lexically_normal().string();
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Could not open config file: " + path.string());
    }
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

}  // namespace

AppConfig AppConfig::load(const std::filesystem::path& path) {
    const std::string content = read_file(path);
    boost::system::error_code error;
    const boost::json::value parsed = boost::json::parse(content, error);
    if (error) {
        throw std::runtime_error("Invalid JSON in " + path.string() + ": " + error.message());
    }

    const auto& root = expect_object(parsed, "config");
    const auto& server = expect_object(require_field(root, "server", ""), "server");
    const auto& storage = expect_object(require_field(root, "storage", ""), "storage");
    const auto& database = expect_object(require_field(root, "database", ""), "database");
    const auto& pagination = expect_object(require_field(root, "pagination", ""), "pagination");
    const auto& encryption = expect_object(require_field(root, "encryption", ""), "encryption");
    const auto& logging = expect_object(require_field(root, "logging", ""), "logging");

    AppConfig config;
    config.source_path = std::filesystem::absolute(path).lexically_normal().string();
    const auto base = path_base(path);

    config.server.host = require_string(server, "host", "server.");
    const auto port = require_int(server, "port", "server.");
    if (port < 1 || port > 65535) {
        throw std::runtime_error("server.port must be between 1 and 65535");
    }
    config.server.port = static_cast<unsigned short>(port);

    const auto workers = require_int(server, "workerThreads", "server.");
    if (workers < 0 || workers > 256) {
        throw std::runtime_error("server.workerThreads must be between 0 and 256 (0 selects the hardware concurrency)");
    }
    config.server.worker_threads = static_cast<int>(workers);

    const auto timeout = require_int(server, "requestTimeoutSeconds", "server.");
    if (timeout < 1 || timeout > 86400) {
        throw std::runtime_error("server.requestTimeoutSeconds must be between 1 and 86400");
    }
    config.server.request_timeout_seconds = static_cast<int>(timeout);

    config.storage.directory = resolve_path(base, require_string(storage, "directory", "storage."));
    const auto max_size = require_int(storage, "maxFileSizeBytes", "storage.");
    if (max_size < 1) {
        throw std::runtime_error("storage.maxFileSizeBytes must be greater than 0");
    }
    config.storage.max_file_size_bytes = max_size;

    config.database.path = resolve_path(base, require_string(database, "path", "database."));

    const auto max_limit = require_int(pagination, "maxLimit", "pagination.");
    const auto default_limit = require_int(pagination, "defaultLimit", "pagination.");
    if (max_limit < 1 || max_limit > 100) {
        throw std::runtime_error("pagination.maxLimit must be between 1 and 100");
    }
    if (default_limit < 1 || default_limit > max_limit) {
        throw std::runtime_error("pagination.defaultLimit must be between 1 and pagination.maxLimit");
    }
    config.pagination.max_limit = static_cast<int>(max_limit);
    config.pagination.default_limit = static_cast<int>(default_limit);

    config.encryption.algorithm = require_string(encryption, "algorithm", "encryption.");
    if (config.encryption.algorithm != "AES-256-GCM") {
        throw std::runtime_error("encryption.algorithm must be AES-256-GCM");
    }
    config.encryption.key_environment_variable = require_string(encryption, "keyEnvironmentVariable", "encryption.");
    if (!is_env_name(config.encryption.key_environment_variable)) {
        throw std::runtime_error("encryption.keyEnvironmentVariable must be an environment variable name");
    }

    config.logging.level = require_string(logging, "level", "logging.");
    if (!is_log_level(config.logging.level)) {
        throw std::runtime_error("logging.level must be one of: debug, info, warn, error");
    }

    return config;
}

}  // namespace fileserver
