#include "test_framework.hpp"
#include "test_helpers.hpp"

#include <boost/beast/http.hpp>
#include <boost/json.hpp>

#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <vector>

using fileserver::test::ApiFixture;
using fileserver::test::build_multipart;
using fileserver::test::require_error_envelope;

namespace http = boost::beast::http;

namespace {

bool looks_like_uuid(const std::string& value) {
    static const std::regex pattern(
        "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$");
    return std::regex_match(value, pattern);
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

}  // namespace

// ---- Positive scenarios ----

TEST(UploadPositiveWithoutEncryption) {
    ApiFixture app;
    const std::string payload = "hello world";
    const auto response = app.upload("report.txt", payload, "text/plain", "false");
    REQUIRE(response.result() == http::status::created);

    const auto body = ApiFixture::json_body(response).as_object();
    REQUIRE(looks_like_uuid(std::string(body.at("id").as_string())));
    REQUIRE(std::string(body.at("name").as_string()) == "report.txt");
    REQUIRE(body.at("size").as_int64() == static_cast<std::int64_t>(payload.size()));
    REQUIRE(std::string(body.at("contentType").as_string()) == "text/plain");
    REQUIRE(body.at("encrypted").as_bool() == false);
    REQUIRE(body.contains("uploadedAt"));
    REQUIRE(body.size() == 6);
    REQUIRE(!body.contains("storage_path"));
    REQUIRE(!body.contains("storagePath"));
    REQUIRE(response["Location"] == "/api/v1/files/" + std::string(body.at("id").as_string()));
    REQUIRE(response.find("X-Request-Id") != response.end());
    REQUIRE(read_file(app.root() / "files" / std::string(body.at("id").as_string())) == payload);
}

TEST(UploadPositiveWithEncryption) {
    ApiFixture app;
    const std::string payload = "secret-bytes-123";
    const auto response = app.upload("secret.bin", payload, "application/octet-stream", "true");
    REQUIRE(response.result() == http::status::created);

    const auto body = ApiFixture::json_body(response).as_object();
    REQUIRE(body.at("encrypted").as_bool() == true);
    REQUIRE(body.at("size").as_int64() == static_cast<std::int64_t>(payload.size()));
    const auto on_disk = read_file(app.root() / "files" / std::string(body.at("id").as_string()));
    REQUIRE(on_disk != payload);
    REQUIRE(on_disk.size() == payload.size() + 12 + 16);
}

TEST(UploadPositiveOmitsEncryptDefaultsToFalse) {
    ApiFixture app;
    const auto response = app.upload("plain.txt", "data", "text/plain", std::nullopt);
    REQUIRE(response.result() == http::status::created);
    REQUIRE(ApiFixture::json_body(response).as_object().at("encrypted").as_bool() == false);
}

TEST(UploadPositiveEncryptBooleanSynonyms) {
    ApiFixture app;
    for (const char* value : {"true", "1", "yes", "on"}) {
        const auto response = app.upload("syn.bin", "x", "application/octet-stream", value);
        REQUIRE(response.result() == http::status::created);
        REQUIRE(ApiFixture::json_body(response).as_object().at("encrypted").as_bool() == true);
    }
    for (const char* value : {"false", "0", "no", "off"}) {
        const auto response = app.upload("syn.txt", "x", "text/plain", value);
        REQUIRE(response.result() == http::status::created);
        REQUIRE(ApiFixture::json_body(response).as_object().at("encrypted").as_bool() == false);
    }
}

TEST(UploadPositiveEmptyFileContent) {
    ApiFixture app;
    const auto response = app.upload("empty.txt", "", "text/plain", "false");
    REQUIRE(response.result() == http::status::created);
    const auto body = ApiFixture::json_body(response).as_object();
    REQUIRE(body.at("size").as_int64() == 0);
    REQUIRE(read_file(app.root() / "files" / std::string(body.at("id").as_string())).empty());
}

TEST(UploadPositivePdfContentType) {
    ApiFixture app;
    const auto response = app.upload("doc.pdf", "%PDF-1.4", "application/pdf", "false");
    REQUIRE(response.result() == http::status::created);
    REQUIRE(std::string(ApiFixture::json_body(response).as_object().at("contentType").as_string()) ==
            "application/pdf");
}

TEST(UploadPositiveSanitizesPathTraversalFilename) {
    ApiFixture app;
    const auto response = app.upload("../../evil.txt", "payload", "text/plain", "false");
    REQUIRE(response.result() == http::status::created);
    const auto body = ApiFixture::json_body(response).as_object();
    REQUIRE(std::string(body.at("name").as_string()) == "evil.txt");
    REQUIRE(!std::filesystem::exists(app.root() / "evil.txt"));
    REQUIRE(std::filesystem::is_regular_file(app.root() / "files" / std::string(body.at("id").as_string())));
}

TEST(UploadPositiveEchoesClientRequestId) {
    ApiFixture app;
    const auto response = app.upload("a.txt", "a", "text/plain", "false", "req-client-upload");
    REQUIRE(response.result() == http::status::created);
    REQUIRE(std::string(response["X-Request-Id"]) == "req-client-upload");
    REQUIRE(std::string(ApiFixture::json_body(response).as_object().at("id").as_string()).size() > 0);
}

TEST(UploadPositiveExactMaxSizeSucceeds) {
    ApiFixture app(ApiFixture::Options(true, 64));
    const std::string payload(64, 'b');
    const auto response = app.upload("exact.bin", payload, "application/octet-stream", "false");
    REQUIRE(response.result() == http::status::created);
    REQUIRE(ApiFixture::json_body(response).as_object().at("size").as_int64() == 64);
}

TEST(UploadPositiveUniqueIdsForMultipleUploads) {
    ApiFixture app;
    std::vector<std::string> ids;
    for (int i = 0; i < 3; ++i) {
        const auto body = ApiFixture::json_body(app.upload("f.txt", "x")).as_object();
        ids.push_back(std::string(body.at("id").as_string()));
    }
    REQUIRE(ids[0] != ids[1]);
    REQUIRE(ids[1] != ids[2]);
    REQUIRE(ids[0] != ids[2]);
}

// ---- Negative scenarios ----

TEST(UploadNegativeMissingFileReturns400) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.set(http::field::content_type, "multipart/form-data; boundary=----UnitTestBoundary");
    request.body() =
        "------UnitTestBoundary\r\n"
        "Content-Disposition: form-data; name=\"encrypt\"\r\n\r\n"
        "false\r\n"
        "------UnitTestBoundary--\r\n";
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::bad_request, "BAD_REQUEST");
}

TEST(UploadNegativeEmptyFilenameReturns400) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.set(http::field::content_type, "multipart/form-data; boundary=----UnitTestBoundary");
    request.body() = build_multipart("", "data", "text/plain", "false");
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::bad_request, "BAD_REQUEST");
}

TEST(UploadNegativeMissingFilenameReturns400) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.set(http::field::content_type, "multipart/form-data; boundary=----UnitTestBoundary");
    request.body() = build_multipart("ignored", "data", "text/plain", "false", "----UnitTestBoundary", false);
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::bad_request, "BAD_REQUEST");
}

TEST(UploadNegativeInvalidEncryptReturns400) {
    ApiFixture app;
    require_error_envelope(app.upload("a.txt", "x", "text/plain", "maybe"), http::status::bad_request,
                           "BAD_REQUEST");
}

TEST(UploadNegativeEmptyBodyReturns400) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.set(http::field::content_type, "multipart/form-data; boundary=----UnitTestBoundary");
    request.body() = "";
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::bad_request, "BAD_REQUEST");
}

TEST(UploadNegativeMissingBoundaryReturns400) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.set(http::field::content_type, "multipart/form-data");
    request.body() = "not-a-multipart-body";
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::bad_request, "BAD_REQUEST");
}

TEST(UploadNegativeWrongContentTypeReturns415) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.set(http::field::content_type, "application/json");
    request.body() = "{}";
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::unsupported_media_type,
                           "UNSUPPORTED_MEDIA_TYPE");
}

TEST(UploadNegativeMissingContentTypeReturns415) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.body() = "x";
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::unsupported_media_type,
                           "UNSUPPORTED_MEDIA_TYPE");
}

TEST(UploadNegativePayloadTooLargeReturns413) {
    ApiFixture app(ApiFixture::Options(true, 16));
    const std::string payload(17, 'a');
    require_error_envelope(app.upload("big.bin", payload, "application/octet-stream", "false"),
                           http::status::payload_too_large, "PAYLOAD_TOO_LARGE");
}

TEST(UploadNegativeEncryptWithoutKeyReturns400) {
    ApiFixture app(false);
    require_error_envelope(app.upload("secret.bin", "secret", "application/octet-stream", "true"),
                           http::status::bad_request, "BAD_REQUEST");
}

TEST(UploadNegativeDuplicateFilePartsReturns400) {
    ApiFixture app;
    const std::string body =
        "------UnitTestBoundary\r\n"
        "Content-Disposition: form-data; name=\"file\"; filename=\"a.txt\"\r\n"
        "Content-Type: text/plain\r\n\r\n"
        "one\r\n"
        "------UnitTestBoundary\r\n"
        "Content-Disposition: form-data; name=\"file\"; filename=\"b.txt\"\r\n"
        "Content-Type: text/plain\r\n\r\n"
        "two\r\n"
        "------UnitTestBoundary--\r\n";
    http::request<http::string_body> request;
    request.method(http::verb::post);
    request.target("/api/v1/files");
    request.version(11);
    request.set(http::field::content_type, "multipart/form-data; boundary=----UnitTestBoundary");
    request.body() = body;
    request.prepare_payload();
    require_error_envelope(app.dispatch(std::move(request)), http::status::bad_request, "BAD_REQUEST");
}

TEST(UploadNegativeMethodNotAllowedReturns405) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::put);
    request.target("/api/v1/files");
    request.version(11);
    const auto response = app.dispatch(std::move(request));
    REQUIRE(response.result() == http::status::method_not_allowed);
    REQUIRE(std::string(response[http::field::allow]).find("POST") != std::string::npos);
}
