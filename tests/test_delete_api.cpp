#include "test_framework.hpp"
#include "test_helpers.hpp"

#include <boost/beast/http.hpp>
#include <boost/json.hpp>

#include <filesystem>
#include <string>

using fileserver::test::ApiFixture;
using fileserver::test::require_error_envelope;

namespace http = boost::beast::http;

// ---- Positive scenarios ----

TEST(DeletePositiveExistingFile) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("report.txt", "hello")).as_object();
    const std::string file_id(uploaded.at("id").as_string());
    const auto stored = app.root() / "files" / file_id;
    REQUIRE(std::filesystem::is_regular_file(stored));

    const auto response = app.remove(file_id);
    REQUIRE(response.result() == http::status::no_content);
    REQUIRE(response.body().empty());
    REQUIRE(response.find("X-Request-Id") != response.end());
    REQUIRE(!std::filesystem::exists(stored));
}

TEST(DeletePositiveEncryptedFile) {
    ApiFixture app;
    const auto uploaded =
        ApiFixture::json_body(app.upload("secret.bin", "secret", "application/octet-stream", "true"))
            .as_object();
    const std::string file_id(uploaded.at("id").as_string());
    REQUIRE(std::filesystem::is_regular_file(app.root() / "files" / file_id));

    const auto response = app.remove(file_id);
    REQUIRE(response.result() == http::status::no_content);
    REQUIRE(!std::filesystem::exists(app.root() / "files" / file_id));
}

TEST(DeletePositiveRemovesMetadataWhenDiskFileAlreadyGone) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("ghost.txt", "ghost")).as_object();
    const std::string file_id(uploaded.at("id").as_string());
    const auto stored = app.root() / "files" / file_id;
    std::filesystem::remove(stored);
    REQUIRE(!std::filesystem::exists(stored));

    const auto response = app.remove(file_id);
    REQUIRE(response.result() == http::status::no_content);
}

TEST(DeletePositiveEchoesClientRequestId) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("a.txt", "a")).as_object();
    const auto response =
        app.remove(std::string(uploaded.at("id").as_string()), "req-delete-1");
    REQUIRE(response.result() == http::status::no_content);
    REQUIRE(std::string(response["X-Request-Id"]) == "req-delete-1");
}

TEST(DeletePositiveUppercaseUuidFormatAccepted) {
    ApiFixture app;
    // Path-parameter validation accepts uppercase UUID format (OpenAPI uuid).
    // Unknown uppercase id must not be rejected as BAD_REQUEST.
    const auto response = app.remove("A9E84E21-95D0-4C88-BCB2-52B99B4D8470");
    REQUIRE(response.result() == http::status::not_found);
    REQUIRE(std::string(ApiFixture::json_body(response).as_object().at("code").as_string()) ==
            "FILE_NOT_FOUND");
}

// ---- Negative scenarios ----

TEST(DeleteNegativeMissingFileReturns404) {
    ApiFixture app;
    require_error_envelope(app.remove("a9e84e21-95d0-4c88-bcb2-52b99b4d8470"), http::status::not_found,
                           "FILE_NOT_FOUND");
}

TEST(DeleteNegativeInvalidUuidReturns400) {
    ApiFixture app;
    for (const char* id : {"not-a-uuid", "123", "", "a9e84e21-95d0-4c88-bcb2"}) {
        if (std::string(id).empty()) {
            continue;
        }
        require_error_envelope(app.remove(id), http::status::bad_request, "BAD_REQUEST");
    }
}

TEST(DeleteNegativeSecondDeleteReturns404) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("once.txt", "x")).as_object();
    const std::string file_id(uploaded.at("id").as_string());

    REQUIRE(app.remove(file_id).result() == http::status::no_content);
    require_error_envelope(app.remove(file_id), http::status::not_found, "FILE_NOT_FOUND");
}

TEST(DeleteNegativeMethodNotAllowedReturns405) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("m.txt", "m")).as_object();
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files/" + std::string(uploaded.at("id").as_string()));
    request.version(11);
    const auto response = app.dispatch(std::move(request));
    REQUIRE(response.result() == http::status::method_not_allowed);
    REQUIRE(std::string(response[http::field::allow]).find("DELETE") != std::string::npos);
}
