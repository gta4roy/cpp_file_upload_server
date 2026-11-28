#pragma once

#include "api/files_controller.hpp"
#include "config/app_config.hpp"
#include "http/router.hpp"
#include "log.hpp"
#include "service/file_service.hpp"
#include "test_framework.hpp"

#include <boost/beast/http.hpp>
#include <boost/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>
#include <vector>

namespace fileserver::test {

inline constexpr const char* kTestEncryptionKey =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

inline std::filesystem::path make_temp_root(std::string_view prefix) {
    const auto root =
        std::filesystem::temp_directory_path() / (std::string(prefix) + "-" + std::to_string(::getpid()) +
                                                  "-" + std::to_string(std::rand()));
    std::filesystem::create_directories(root / "files");
    std::filesystem::create_directories(root / "config");
    return root;
}

inline AppConfig make_test_config(const std::filesystem::path& root, std::int64_t max_bytes = 1024 * 1024) {
    AppConfig config;
    config.source_path = (root / "config" / "server.json").string();
    config.server.host = "127.0.0.1";
    config.server.port = 0;
    config.server.worker_threads = 1;
    config.server.request_timeout_seconds = 30;
    config.storage.directory = (root / "files").string();
    config.storage.max_file_size_bytes = max_bytes;
    config.database.path = (root / "metadata.db").string();
    config.pagination.default_limit = 20;
    config.pagination.max_limit = 100;
    config.encryption.algorithm = "AES-256-GCM";
    config.encryption.key_environment_variable = "FILE_SERVER_ENCRYPTION_KEY";
    config.logging.level = "error";
    return config;
}

inline std::string escape_multipart_filename(std::string_view filename) {
    std::string escaped;
    escaped.reserve(filename.size());
    for (char ch : filename) {
        if (ch == '\\' || ch == '"') {
            escaped.push_back('\\');
        }
        escaped.push_back(ch);
    }
    return escaped;
}

inline std::string build_multipart(std::string_view filename,
                                   std::string_view content,
                                   std::string_view content_type = "application/octet-stream",
                                   std::optional<std::string_view> encrypt = std::nullopt,
                                   std::string_view boundary = "----UnitTestBoundary",
                                   bool include_filename = true) {
    std::ostringstream body;
    body << "--" << boundary << "\r\n";
    if (include_filename) {
        body << "Content-Disposition: form-data; name=\"file\"; filename=\""
             << escape_multipart_filename(filename) << "\"\r\n";
    } else {
        body << "Content-Disposition: form-data; name=\"file\"\r\n";
    }
    body << "Content-Type: " << content_type << "\r\n\r\n" << content << "\r\n";
    if (encrypt) {
        body << "--" << boundary << "\r\n"
             << "Content-Disposition: form-data; name=\"encrypt\"\r\n\r\n"
             << *encrypt << "\r\n";
    }
    body << "--" << boundary << "--\r\n";
    return body.str();
}

inline void require_error_envelope(const boost::beast::http::response<boost::beast::http::string_body>& response,
                                   boost::beast::http::status status,
                                   std::string_view code) {
    REQUIRE(response.result() == status);
    REQUIRE(std::string(response[boost::beast::http::field::content_type]).find("application/json") !=
            std::string::npos);
    const auto body = boost::json::parse(response.body()).as_object();
    REQUIRE(std::string(body.at("code").as_string()) == std::string(code));
    REQUIRE(body.at("message").is_string());
    REQUIRE(!std::string(body.at("message").as_string()).empty());
    REQUIRE(body.at("requestId").is_string());
    REQUIRE(!std::string(body.at("requestId").as_string()).empty());
    REQUIRE(body.size() == 3);
    REQUIRE(response.find("X-Request-Id") != response.end());
}

class ApiFixture {
public:
    struct Options {
        bool with_encryption_key;
        std::int64_t max_file_size_bytes;

        Options() : with_encryption_key(true), max_file_size_bytes(1024 * 1024) {}
        Options(bool with_key, std::int64_t max_bytes)
            : with_encryption_key(with_key), max_file_size_bytes(max_bytes) {}
    };

    explicit ApiFixture(Options options = Options())
        : root_(make_temp_root("file-server-test")),
          config_(make_test_config(root_, options.max_file_size_bytes)) {
        set_log_level("error");
        if (options.with_encryption_key) {
            ::setenv("FILE_SERVER_ENCRYPTION_KEY", kTestEncryptionKey, 1);
        } else {
            ::unsetenv("FILE_SERVER_ENCRYPTION_KEY");
        }
        service_ = make_file_service(config_);
        controller_ = std::make_unique<FilesController>(config_, *service_);
        controller_->register_routes(router_);
    }

    // Compatibility constructor used by existing tests.
    explicit ApiFixture(bool with_encryption_key)
        : ApiFixture(Options(with_encryption_key, 1024 * 1024)) {}

    ~ApiFixture() {
        std::error_code error;
        std::filesystem::remove_all(root_, error);
    }

    ApiFixture(const ApiFixture&) = delete;
    ApiFixture& operator=(const ApiFixture&) = delete;

    const std::filesystem::path& root() const {
        return root_;
    }

    const AppConfig& config() const {
        return config_;
    }

    FileService& service() {
        return *service_;
    }

    using Request = Router::Request;
    using Response = Router::Response;

    Response dispatch(Request request) {
        return router_.dispatch(request);
    }

    Response upload(std::string_view filename,
                    std::string_view content,
                    std::string_view content_type = "text/plain",
                    std::optional<std::string_view> encrypt = "false",
                    std::optional<std::string_view> request_id = std::nullopt) {
        constexpr std::string_view boundary = "----UnitTestBoundary";
        Request request;
        request.method(boost::beast::http::verb::post);
        request.target("/api/v1/files");
        request.version(11);
        request.set(boost::beast::http::field::content_type,
                    std::string("multipart/form-data; boundary=") + std::string(boundary));
        if (request_id) {
            request.set("X-Request-Id", std::string(*request_id));
        }
        request.body() = build_multipart(filename, content, content_type, encrypt, boundary);
        request.prepare_payload();
        return dispatch(std::move(request));
    }

    Response list(std::string_view query = "", std::optional<std::string_view> request_id = std::nullopt) {
        Request request;
        request.method(boost::beast::http::verb::get);
        if (query.empty()) {
            request.target("/api/v1/files");
        } else {
            request.target("/api/v1/files?" + std::string(query));
        }
        request.version(11);
        if (request_id) {
            request.set("X-Request-Id", std::string(*request_id));
        }
        return dispatch(std::move(request));
    }

    Response download(std::string_view file_id, std::optional<std::string_view> request_id = std::nullopt) {
        Request request;
        request.method(boost::beast::http::verb::get);
        request.target("/api/v1/files/" + std::string(file_id) + "/content");
        request.version(11);
        if (request_id) {
            request.set("X-Request-Id", std::string(*request_id));
        }
        return dispatch(std::move(request));
    }

    Response remove(std::string_view file_id, std::optional<std::string_view> request_id = std::nullopt) {
        Request request;
        request.method(boost::beast::http::verb::delete_);
        request.target("/api/v1/files/" + std::string(file_id));
        request.version(11);
        if (request_id) {
            request.set("X-Request-Id", std::string(*request_id));
        }
        return dispatch(std::move(request));
    }

    static boost::json::value json_body(const Response& response) {
        return boost::json::parse(response.body());
    }

private:
    std::filesystem::path root_;
    AppConfig config_;
    std::unique_ptr<FileService> service_;
    std::unique_ptr<FilesController> controller_;
    Router router_;
};

}  // namespace fileserver::test
