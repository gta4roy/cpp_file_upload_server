#include "http/http_server.hpp"

#include "api/files_controller.hpp"
#include "http/responses.hpp"
#include "http/router.hpp"
#include "log.hpp"
#include "service/file_service.hpp"

#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fileserver {
namespace {

namespace beast = boost::beast;
namespace http = beast::http;
namespace net = boost::asio;
using tcp = net::ip::tcp;

// Extra room for multipart boundaries and part headers. The exact file-size
// check belongs in the upload implementation; this limit only stops the
// connection from reading without bound. The template still buffers the body.
constexpr std::uint64_t kMultipartFramingAllowance = 256 * 1024;

class HttpSession : public std::enable_shared_from_this<HttpSession> {
public:
    HttpSession(tcp::socket&& socket, Router& router, std::chrono::seconds timeout, std::int64_t max_file_size)
        : stream_(std::move(socket)),
          router_(router),
          timeout_(timeout),
          max_file_size_(max_file_size),
          body_limit_(static_cast<std::uint64_t>(max_file_size) + kMultipartFramingAllowance) {}

    void run() {
        net::dispatch(stream_.get_executor(), beast::bind_front_handler(&HttpSession::do_read, shared_from_this()));
    }

private:
    beast::tcp_stream stream_;
    beast::flat_buffer buffer_;
    std::optional<http::request_parser<http::string_body>> parser_;
    http::response<http::string_body> response_;
    Router& router_;
    std::chrono::seconds timeout_;
    std::int64_t max_file_size_;
    std::uint64_t body_limit_;
    bool close_after_write_ = false;

    void do_read() {
        parser_.emplace();
        parser_->body_limit(body_limit_);
        stream_.expires_after(timeout_);
        http::async_read(stream_, buffer_, *parser_,
                         beast::bind_front_handler(&HttpSession::on_read, shared_from_this()));
    }

    void on_read(beast::error_code ec, std::size_t) {
        if (ec == http::error::end_of_stream) {
            return do_close();
        }
        if (ec == http::error::body_limit) {
            response_ = make_payload_too_large_response(request_id_from_parser(), version_from_parser(), max_file_size_);
            close_after_write_ = true;
            return do_write();
        }
        if (ec) {
            if (ec != beast::error::timeout && ec != net::error::operation_aborted) {
                log_debug(std::string("read ended: ") + ec.message());
            }
            return do_close();
        }

        auto request = parser_->release();
        parser_.reset();
        try {
            response_ = router_.dispatch(request);
        } catch (const std::exception& ex) {
            log_error(std::string("request dispatch failed: ") + ex.what());
            const std::string request_id = make_request_id();
            response_ = make_error_response(
                ApiError(ErrorCode::InternalError, "An unexpected error occurred while processing the request."),
                request_id);
            finalize_response(response_, request.version(), false, request_id);
        }
        close_after_write_ = response_.need_eof();
        do_write();
    }

    void do_write() {
        stream_.expires_after(timeout_);
        http::async_write(stream_, response_, beast::bind_front_handler(&HttpSession::on_write, shared_from_this()));
    }

    void on_write(beast::error_code ec, std::size_t) {
        if (ec || close_after_write_) {
            return do_close();
        }
        do_read();
    }

    void do_close() {
        beast::error_code ec;
        stream_.socket().shutdown(tcp::socket::shutdown_send, ec);
    }

    unsigned version_from_parser() const {
        if (parser_ && parser_->is_header_done()) {
            return parser_->get().version();
        }
        return 11;
    }

    std::string request_id_from_parser() const {
        if (parser_ && parser_->is_header_done()) {
            try {
                if (const auto supplied = supplied_request_id(parser_->get())) {
                    return *supplied;
                }
            } catch (const ApiError&) {
                // The body is already too large. Keep a generated id.
            }
        }
        return make_request_id();
    }
};

class Listener : public std::enable_shared_from_this<Listener> {
public:
    Listener(net::io_context& ioc, tcp::endpoint endpoint, Router& router, std::chrono::seconds timeout,
             std::int64_t max_file_size, bool v6_only)
        : ioc_(ioc),
          acceptor_(net::make_strand(ioc)),
          router_(router),
          timeout_(timeout),
          max_file_size_(max_file_size) {
        beast::error_code ec;
        acceptor_.open(endpoint.protocol(), ec);
        if (ec) {
            throw std::runtime_error("Failed to open acceptor: " + ec.message());
        }
        acceptor_.set_option(net::socket_base::reuse_address(true), ec);
        if (ec) {
            throw std::runtime_error("Failed to set reuse_address: " + ec.message());
        }
        if (v6_only) {
            acceptor_.set_option(net::ip::v6_only(true), ec);
            if (ec) {
                throw std::runtime_error("Failed to set IPV6_V6ONLY: " + ec.message());
            }
        }
        acceptor_.bind(endpoint, ec);
        if (ec) {
            throw std::runtime_error("Failed to bind " + endpoint.address().to_string() + ":" +
                                     std::to_string(endpoint.port()) + ": " + ec.message());
        }
        acceptor_.listen(net::socket_base::max_listen_connections, ec);
        if (ec) {
            throw std::runtime_error("Failed to listen: " + ec.message());
        }
    }

    void run() {
        do_accept();
    }

private:
    net::io_context& ioc_;
    tcp::acceptor acceptor_;
    Router& router_;
    std::chrono::seconds timeout_;
    std::int64_t max_file_size_;

    void do_accept() {
        acceptor_.async_accept(net::make_strand(ioc_),
                               beast::bind_front_handler(&Listener::on_accept, shared_from_this()));
    }

    void on_accept(beast::error_code ec, tcp::socket socket) {
        if (ec) {
            if (ec != net::error::operation_aborted) {
                log_warn(std::string("accept failed: ") + ec.message());
                do_accept();
            }
            return;
        }
        std::make_shared<HttpSession>(std::move(socket), router_, timeout_, max_file_size_)->run();
        do_accept();
    }
};

}  // namespace

HttpServer::HttpServer(AppConfig config) : config_(std::move(config)) {}

void HttpServer::prepare_directories() const {
    std::filesystem::create_directories(config_.storage.directory);
    const std::filesystem::path database(config_.database.path);
    if (database.has_parent_path() && !database.parent_path().empty()) {
        std::filesystem::create_directories(database.parent_path());
    }
}

int HttpServer::run() {
    set_log_level(config_.logging.level);
    log_info("File Upload and Storage Server 1.0.0");
    log_info("Loaded configuration from " + config_.source_path);
    prepare_directories();
    log_info("Storage directory: " + config_.storage.directory);
    log_info("Metadata database: " + config_.database.path);
    log_info("Maximum upload size: " + std::to_string(config_.storage.max_file_size_bytes) + " bytes");
    log_info("Request timeout: " + std::to_string(config_.server.request_timeout_seconds) + "s");

    const char* key = std::getenv(config_.encryption.key_environment_variable.c_str());
    if (key == nullptr || key[0] == '\0') {
        log_warn("Environment variable " + config_.encryption.key_environment_variable +
                 " is not set. Encrypted uploads cannot succeed until it is provided.");
    } else {
        log_info("Encryption key environment variable " + config_.encryption.key_environment_variable + " is set");
    }

    auto service = make_file_service(config_);
    FilesController controller(config_, *service);
    Router router;
    controller.register_routes(router);

    unsigned threads = static_cast<unsigned>(config_.server.worker_threads);
    if (threads == 0) {
        threads = std::thread::hardware_concurrency();
    }
    if (threads == 0) {
        threads = 1;
    }
    log_info("Worker threads: " + std::to_string(threads));

    const auto timeout = std::chrono::seconds(config_.server.request_timeout_seconds);
    net::io_context ioc{static_cast<int>(threads)};
    std::signal(SIGPIPE, SIG_IGN);

    boost::system::error_code address_error;
    const auto address = net::ip::make_address(config_.server.host, address_error);
    if (address_error) {
        throw std::runtime_error("Invalid server.host '" + config_.server.host + "': " + address_error.message());
    }

    auto start_listener = [&](const tcp::endpoint& endpoint, bool v6_only) {
        std::make_shared<Listener>(ioc, endpoint, router, timeout, config_.storage.max_file_size_bytes, v6_only)->run();
        log_info("Listening on " + endpoint.address().to_string() + ":" + std::to_string(endpoint.port()));
    };
    start_listener(tcp::endpoint{address, config_.server.port}, false);
    if (config_.server.host == "0.0.0.0") {
        try {
            start_listener(tcp::endpoint{net::ip::make_address("::"), config_.server.port}, true);
        } catch (const std::exception& ex) {
            log_warn(std::string("IPv6 listener was not started: ") + ex.what());
        }
    }

    net::signal_set signals(ioc, SIGINT, SIGTERM);
    signals.async_wait([&ioc](const boost::system::error_code& ec, int) {
        if (ec) {
            return;
        }
        log_info("Shutdown signal received");
        ioc.stop();
    });

    std::vector<std::thread> workers;
    workers.reserve(threads - 1);
    for (unsigned i = 1; i < threads; ++i) {
        workers.emplace_back([&ioc] { ioc.run(); });
    }

    try {
        ioc.run();
    } catch (...) {
        ioc.stop();
        for (auto& worker : workers) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        throw;
    }
    for (auto& worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    log_info("Server stopped");
    return 0;
}

}  // namespace fileserver
