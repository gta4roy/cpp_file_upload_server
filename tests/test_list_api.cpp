#include "test_framework.hpp"
#include "test_helpers.hpp"

#include <boost/beast/http.hpp>
#include <boost/json.hpp>

#include <set>
#include <string>
#include <vector>

using fileserver::test::ApiFixture;
using fileserver::test::require_error_envelope;

namespace http = boost::beast::http;

// ---- Positive scenarios ----

TEST(ListPositiveEmpty) {
    ApiFixture app;
    const auto response = app.list();
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(response.find("X-Request-Id") != response.end());

    const auto body = ApiFixture::json_body(response).as_object();
    REQUIRE(body.at("total").as_int64() == 0);
    REQUIRE(body.at("limit").as_int64() == 20);
    REQUIRE(body.at("offset").as_int64() == 0);
    REQUIRE(body.at("files").as_array().empty());
    REQUIRE(body.size() == 4);
}

TEST(ListPositiveReturnsMetadataOnly) {
    ApiFixture app;
    const auto uploaded = ApiFixture::json_body(app.upload("report.txt", "hello")).as_object();
    const auto response = app.list();
    REQUIRE(response.result() == http::status::ok);

    const auto body = ApiFixture::json_body(response).as_object();
    REQUIRE(body.at("total").as_int64() == 1);
    REQUIRE(body.at("limit").as_int64() == 20);
    REQUIRE(body.at("offset").as_int64() == 0);

    const auto& files = body.at("files").as_array();
    REQUIRE(files.size() == 1);
    const auto& item = files.at(0).as_object();
    REQUIRE(std::string(item.at("id").as_string()) == std::string(uploaded.at("id").as_string()));
    REQUIRE(std::string(item.at("name").as_string()) == "report.txt");
    REQUIRE(item.at("size").as_int64() == 5);
    REQUIRE(item.at("encrypted").as_bool() == false);
    REQUIRE(item.contains("contentType"));
    REQUIRE(item.contains("uploadedAt"));
    REQUIRE(!item.contains("storage_path"));
    REQUIRE(!item.contains("storagePath"));
    REQUIRE(!item.contains("stored_filename"));
    REQUIRE(item.size() == 6);
}

TEST(ListPositiveIncludesEncryptedMetadata) {
    ApiFixture app;
    const auto uploaded =
        ApiFixture::json_body(app.upload("secret.bin", "secret", "application/octet-stream", "true"))
            .as_object();
    const auto body = ApiFixture::json_body(app.list()).as_object();
    REQUIRE(body.at("total").as_int64() == 1);
    const auto& item = body.at("files").as_array().at(0).as_object();
    REQUIRE(std::string(item.at("id").as_string()) == std::string(uploaded.at("id").as_string()));
    REQUIRE(item.at("encrypted").as_bool() == true);
    REQUIRE(item.at("size").as_int64() == 6);
}

TEST(ListPositivePagination) {
    ApiFixture app;
    std::vector<std::string> ids;
    for (const char* name : {"a.txt", "b.txt", "c.txt"}) {
        const auto uploaded = ApiFixture::json_body(app.upload(name, name)).as_object();
        ids.push_back(std::string(uploaded.at("id").as_string()));
    }

    const auto page1 = ApiFixture::json_body(app.list("limit=2&offset=0")).as_object();
    REQUIRE(page1.at("total").as_int64() == 3);
    REQUIRE(page1.at("limit").as_int64() == 2);
    REQUIRE(page1.at("offset").as_int64() == 0);
    REQUIRE(page1.at("files").as_array().size() == 2);

    const auto page2 = ApiFixture::json_body(app.list("limit=2&offset=2")).as_object();
    REQUIRE(page2.at("total").as_int64() == 3);
    REQUIRE(page2.at("limit").as_int64() == 2);
    REQUIRE(page2.at("offset").as_int64() == 2);
    REQUIRE(page2.at("files").as_array().size() == 1);

    std::set<std::string> listed;
    for (const auto& page : {page1, page2}) {
        for (const auto& file : page.at("files").as_array()) {
            listed.insert(std::string(file.as_object().at("id").as_string()));
        }
    }
    REQUIRE(listed.size() == 3);
    for (const auto& id : ids) {
        REQUIRE(listed.count(id) == 1);
    }
}

TEST(ListPositiveDefaultPaginationParams) {
    ApiFixture app;
    REQUIRE(app.upload("one.txt", "one").result() == http::status::created);
    const auto body = ApiFixture::json_body(app.list()).as_object();
    REQUIRE(body.at("limit").as_int64() == 20);
    REQUIRE(body.at("offset").as_int64() == 0);
}

TEST(ListPositiveLimitBoundaries) {
    ApiFixture app;
    for (int i = 0; i < 3; ++i) {
        REQUIRE(app.upload("n.txt", "n").result() == http::status::created);
    }
    const auto min_page = ApiFixture::json_body(app.list("limit=1&offset=0")).as_object();
    REQUIRE(min_page.at("limit").as_int64() == 1);
    REQUIRE(min_page.at("files").as_array().size() == 1);

    const auto max_page = ApiFixture::json_body(app.list("limit=100&offset=0")).as_object();
    REQUIRE(max_page.at("limit").as_int64() == 100);
    REQUIRE(max_page.at("total").as_int64() == 3);
    REQUIRE(max_page.at("files").as_array().size() == 3);
}

TEST(ListPositiveOffsetBeyondTotal) {
    ApiFixture app;
    REQUIRE(app.upload("only.txt", "only").result() == http::status::created);
    const auto body = ApiFixture::json_body(app.list("limit=10&offset=50")).as_object();
    REQUIRE(body.at("total").as_int64() == 1);
    REQUIRE(body.at("offset").as_int64() == 50);
    REQUIRE(body.at("files").as_array().empty());
}

TEST(ListPositiveDoesNotIncludeDeletedFiles) {
    ApiFixture app;
    const auto keep = ApiFixture::json_body(app.upload("keep.txt", "keep")).as_object();
    const auto drop = ApiFixture::json_body(app.upload("drop.txt", "drop")).as_object();
    REQUIRE(app.remove(std::string(drop.at("id").as_string())).result() == http::status::no_content);

    const auto body = ApiFixture::json_body(app.list()).as_object();
    REQUIRE(body.at("total").as_int64() == 1);
    const auto& files = body.at("files").as_array();
    REQUIRE(files.size() == 1);
    REQUIRE(std::string(files.at(0).as_object().at("id").as_string()) ==
            std::string(keep.at("id").as_string()));
}

TEST(ListPositiveEchoesClientRequestId) {
    ApiFixture app;
    const auto response = app.list("", "req-list-1");
    REQUIRE(response.result() == http::status::ok);
    REQUIRE(std::string(response["X-Request-Id"]) == "req-list-1");
}

// ---- Negative scenarios ----

TEST(ListNegativeInvalidLimit) {
    ApiFixture app;
    for (const char* query : {"limit=0", "limit=101", "limit=abc", "limit=-5"}) {
        require_error_envelope(app.list(query), http::status::bad_request, "BAD_REQUEST");
    }
}

TEST(ListNegativeInvalidOffset) {
    ApiFixture app;
    for (const char* query : {"offset=-1", "offset=nope", "offset=1.5"}) {
        require_error_envelope(app.list(query), http::status::bad_request, "BAD_REQUEST");
    }
}

TEST(ListNegativeMethodNotAllowedReturns405) {
    ApiFixture app;
    http::request<http::string_body> request;
    request.method(http::verb::patch);
    request.target("/api/v1/files");
    request.version(11);
    const auto response = app.dispatch(std::move(request));
    REQUIRE(response.result() == http::status::method_not_allowed);
    REQUIRE(std::string(response[http::field::allow]).find("GET") != std::string::npos);
}
