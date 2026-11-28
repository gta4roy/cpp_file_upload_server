#include "multipart/multipart_parser.hpp"
#include "model/api_error.hpp"
#include "test_framework.hpp"
#include "test_helpers.hpp"

using fileserver::ApiError;
using fileserver::ErrorCode;
using fileserver::parse_multipart_upload;
using fileserver::test::build_multipart;

TEST(MultipartParsesFileAndEncrypt) {
    const auto body = build_multipart("report.pdf", "hello", "application/pdf", "true");
    const auto parsed =
        parse_multipart_upload("multipart/form-data; boundary=----UnitTestBoundary", body);
    REQUIRE(parsed.original_filename == "report.pdf");
    REQUIRE(parsed.content_type == "application/pdf");
    REQUIRE(parsed.encrypt);
    REQUIRE(parsed.content.size() == 5);
    REQUIRE(std::string(parsed.content.begin(), parsed.content.end()) == "hello");
}

TEST(MultipartDefaultsEncryptToFalse) {
    const auto body = build_multipart("a.txt", "x", "text/plain");
    const auto parsed =
        parse_multipart_upload("multipart/form-data; boundary=----UnitTestBoundary", body);
    REQUIRE(!parsed.encrypt);
}

TEST(MultipartRejectsMissingFile) {
    const std::string body =
        "------UnitTestBoundary\r\n"
        "Content-Disposition: form-data; name=\"encrypt\"\r\n\r\n"
        "false\r\n"
        "------UnitTestBoundary--\r\n";
    try {
        parse_multipart_upload("multipart/form-data; boundary=----UnitTestBoundary", body);
        REQUIRE(false);
    } catch (const ApiError& error) {
        REQUIRE(error.code() == ErrorCode::BadRequest);
    }
}

TEST(MultipartSanitizesPathTraversalFilename) {
    const auto body = build_multipart("../../evil.txt", "payload", "text/plain", "false");
    const auto parsed =
        parse_multipart_upload("multipart/form-data; boundary=----UnitTestBoundary", body);
    REQUIRE(parsed.original_filename == "evil.txt");
}
