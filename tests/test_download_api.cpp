#include "test_framework.hpp"
#include "test_helpers.hpp"

#include <boost/beast/http.hpp>
#include <boost/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>

using fileserver::test::ApiFixture;
using fileserver::test::require_error_envelope;

namespace http = boost::beast::http;

namespace {

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

}  // namespace

// ---- Positive scenarios ----

TEST(DownloadPositiveUnencryptedFile) {
    ApiFixture app;
    const std::string payload = "hello download world";
    const auto uploaded =
        ApiFixture::json_body(app.upload("report.txt", payload, "text/plain", "false")).as_object();
    const std::string file_id(uploaded.at("id").as_string());

    const auto response = app.download(file_id);
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(response.body() == payload);
    REQUIRE(std::string(response[http::field::content_type]) == "text/plain");
    REQUIRE(std::string(response[http::field::content_disposition])
                .find("attachment; filename=\"report.txt\"") != std::string::npos);
    REQUIRE(response.find("X-Request-Id") != response.end());
    REQUIRE(response[http::field::content_length] == std::to_string(payload.size()));
}

TEST(DownloadPositiveEncryptedFileReturnsPlaintext) {
    ApiFixture app;
    const std::string payload = "top-secret-bytes";
    const auto uploaded =
        ApiFixture::json_body(app.upload("secret.bin", payload, "application/octet-stream", "true"))
            .as_object();
    const std::string file_id(uploaded.at("id").as_string());

    REQUIRE(read_file(app.root() / "files" / file_id) != payload);

    const auto response = app.download(file_id);
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(response.body() == payload);
    REQUIRE(response[http::field::content_length] == std::to_string(payload.size()));
    REQUIRE(std::string(response[http::field::content_disposition]).find("filename=\"secret.bin\"") !=
            std::string::npos);
}

TEST(DownloadPositiveEmptyFile) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("empty.txt", "", "text/plain")).as_object();
    const auto response = app.download(std::string(uploaded.at("id").as_string()));
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(response.body().empty());
    REQUIRE(response[http::field::content_length] == "0");
}

TEST(DownloadPositivePdfContentTypeAndDisposition) {
    ApiFixture app;
    const auto uploaded =
        ApiFixture::json_body(app.upload("report.pdf", "%PDF", "application/pdf")).as_object();
    const auto response = app.download(std::string(uploaded.at("id").as_string()));
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(std::string(response[http::field::content_type]) == "application/pdf");
    REQUIRE(std::string(response[http::field::content_disposition])
                .find("attachment; filename=\"report.pdf\"") != std::string::npos);
}

TEST(DownloadPositiveEscapesQuotesInFilename) {
    ApiFixture app;
    const auto uploaded =
        ApiFixture::json_body(app.upload("say\"hi\".txt", "hi", "text/plain")).as_object();
    const auto response = app.download(std::string(uploaded.at("id").as_string()));
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(std::string(response[http::field::content_disposition]).find("filename=\"say\\\"hi\\\".txt\"") !=
            std::string::npos);
}

TEST(DownloadPositiveEchoesClientRequestId) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("a.txt", "a")).as_object();
    const auto response = app.download(std::string(uploaded.at("id").as_string()), "req-download-1");
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(std::string(response["X-Request-Id"]) == "req-download-1");
}

// ---- Negative scenarios ----

TEST(DownloadNegativeMissingFileReturns404) {
    ApiFixture app;
    require_error_envelope(app.download("a9e84e21-95d0-4c88-bcb2-52b99b4d8470"), http::status::not_found,
                           "FILE_NOT_FOUND");
}

TEST(DownloadNegativeInvalidUuidReturns400) {
    ApiFixture app;
    for (const char* id : {"not-a-uuid", "abcd", "a9e84e21-95d0-4c88-bcb2"}) {
        require_error_envelope(app.download(id), http::status::bad_request, "BAD_REQUEST");
    }
}

TEST(DownloadNegativeMissingDiskFileReturns404) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("gone.txt", "gone")).as_object();
    const std::string file_id(uploaded.at("id").as_string());
    std::filesystem::remove(app.root() / "files" / file_id);
    require_error_envelope(app.download(file_id), http::status::not_found, "FILE_NOT_FOUND");
}

TEST(DownloadNegativeDecryptionFailureReturns500) {
    ApiFixture app;
    const auto uploaded =
        ApiFixture::json_body(app.upload("broken.bin", "cipher-me", "application/octet-stream", "true"))
            .as_object();
    const std::string file_id(uploaded.at("id").as_string());
    const auto path = app.root() / "files" / file_id;

    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekg(0, std::ios::end);
        const auto size = static_cast<std::streamoff>(file.tellg());
        file.seekg(size - 1);
        char last = 0;
        file.read(&last, 1);
        last = static_cast<char>(last ^ 0xFF);
        file.seekp(size - 1);
        file.write(&last, 1);
    }

    const auto response = app.download(file_id);
    require_error_envelope(response, http::status::internal_server_error, "DECRYPTION_FAILED");
    const std::string message(ApiFixture::json_body(response).as_object().at("message").as_string());
    REQUIRE(message.find("key") == std::string::npos);
    REQUIRE(message.find("nonce") == std::string::npos);
    REQUIRE(message.find("tag") == std::string::npos);
}

TEST(DownloadNegativeAfterDeleteReturns404) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("temp.txt", "temp")).as_object();
    const std::string file_id(uploaded.at("id").as_string());
    REQUIRE(app.remove(file_id).result() == http::status::no_content);
    require_error_envelope(app.download(file_id), http::status::not_found, "FILE_NOT_FOUND");
}

TEST(DownloadNegativeEncryptedWithoutKeyReturns500) {
    using fileserver::AppConfig;
    using fileserver::FilesController;
    using fileserver::Router;
    using fileserver::make_file_service;
    using fileserver::test::kTestEncryptionKey;
    using fileserver::test::make_temp_root;
    using fileserver::test::make_test_config;

    const auto root = make_temp_root("download-no-key");
    auto config = make_test_config(root);
    ::setenv("FILE_SERVER_ENCRYPTION_KEY", kTestEncryptionKey, 1);

    std::string file_id;
    {
        auto service = make_file_service(config);
        FilesController controller(config, *service);
        Router router;
        controller.register_routes(router);

        http::request<http::string_body> request;
        request.method(http::verb::post);
        request.target("/api/v1/files");
        request.version(11);
        request.set(http::field::content_type, "multipart/form-data; boundary=----UnitTestBoundary");
        request.body() = fileserver::test::build_multipart("locked.bin", "secret",
                                                           "application/octet-stream", "true");
        request.prepare_payload();
        const auto response = router.dispatch(request);
        REQUIRE(response.result() == http::status::created);
        file_id = std::string(boost::json::parse(response.body()).as_object().at("id").as_string());
    }

    ::unsetenv("FILE_SERVER_ENCRYPTION_KEY");
    auto service = make_file_service(config);
    FilesController controller(config, *service);
    Router router;
    controller.register_routes(router);

    http::request<http::string_body> request;
    request.method(http::verb::get);
    request.target("/api/v1/files/" + file_id + "/content");
    request.version(11);
    require_error_envelope(router.dispatch(request), http::status::internal_server_error,
                           "INTERNAL_ERROR");

    std::error_code error;
    std::filesystem::remove_all(root, error);
}

TEST(DownloadNegativeMethodNotAllowedReturns405) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("m.txt", "m")).as_object();
    http::request<http::string_body> request;
    request.method(http::verb::delete_);
    request.target("/api/v1/files/" + std::string(uploaded.at("id").as_string()) + "/content");
    request.version(11);
    const auto response = app.dispatch(std::move(request));
    REQUIRE(response.result() == http::status::method_not_allowed);
    REQUIRE(std::string(response[http::field::allow]).find("GET") != std::string::npos);
}
