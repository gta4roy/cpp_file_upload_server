#include "test_framework.hpp"
#include "test_helpers.hpp"

#include <boost/beast/http.hpp>
#include <boost/json.hpp>

#include <string>

using fileserver::test::ApiFixture;
using fileserver::test::require_error_envelope;

namespace http = boost::beast::http;

TEST(CommonUnknownRouteReturns404) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::get);
    request.target("/api/v1/unknown");
    request.version(11);
    require_error_envelope(app.dispatch(std::move(request)), http::status::not_found, "FILE_NOT_FOUND");
}

TEST(CommonRequestIdTooLongReturns400) {
    ApiFixture app;
    const std::string long_id(129, 'a');
    http::request<http::string_body> request;
    request.method(http::verb::get);
    request.target("/api/v1/files");
    request.version(11);
    request.set("X-Request-Id", long_id);
    require_error_envelope(app.dispatch(std::move(request)), http::status::bad_request, "BAD_REQUEST");
}

TEST(CommonGeneratedRequestIdPresentOnSuccess) {
    ApiFixture app;
    const auto response = app.list();
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(response.find("X-Request-Id") != response.end());
    REQUIRE(!std::string(response["X-Request-Id"]).empty());
}

TEST(CommonErrorEnvelopeNeverExposesStoragePath) {
    ApiFixture app;
    const auto response = app.download("a9e84e21-95d0-4c88-bcb2-52b99b4d8470");
    require_error_envelope(response, http::status::not_found, "FILE_NOT_FOUND");
    REQUIRE(response.body().find("storage") == std::string::npos);
    REQUIRE(response.body().find(app.root().string()) == std::string::npos);
}

TEST(CommonEndToEndUploadListDownloadDelete) {
    ApiFixture app;
    const std::string payload = "round-trip-bytes";
    const auto uploaded =
        ApiFixture::json_body(app.upload("trip.bin", payload, "application/octet-stream", "true"))
            .as_object();
    const std::string file_id(uploaded.at("id").as_string());

    const auto listed = ApiFixture::json_body(app.list()).as_object();
    REQUIRE(listed.at("total").as_int64() == 1);
    REQUIRE(std::string(listed.at("files").as_array().at(0).as_object().at("id").as_string()) == file_id);

    const auto downloaded = app.download(file_id);
    REQUIRE(downloaded.result() == http::status::ok);
    REQUIRE(downloaded.body() == payload);

    REQUIRE(app.remove(file_id).result() == http::status::no_content);
    require_error_envelope(app.download(file_id), http::status::not_found, "FILE_NOT_FOUND");
    REQUIRE(ApiFixture::json_body(app.list()).as_object().at("total").as_int64() == 0);
}
