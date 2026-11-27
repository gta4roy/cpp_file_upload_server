#include "http/responses.hpp"

#include "http/request_context.hpp"

#include <boost/json.hpp>

#include <random>
#include <string>

namespace fileserver {
namespace {

constexpr std::string_view kServerName = "file-upload-server";

void trim_in_place(std::string& value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        value.clear();
        return;
    }
    const auto end = value.find_last_not_of(" \t\r\n");
    value = value.substr(begin, end - begin + 1);
}

http::status http_status_for(ErrorCode code) {
    switch (code) {
        case ErrorCode::BadRequest:
            return http::status::bad_request;
        case ErrorCode::FileNotFound:
            return http::status::not_found;
        case ErrorCode::PayloadTooLarge:
            return http::status::payload_too_large;
        case ErrorCode::UnsupportedMediaType:
            return http::status::unsupported_media_type;
        case ErrorCode::InternalError:
            return http::status::internal_server_error;
        case ErrorCode::InsufficientStorage:
            return http::status::insufficient_storage;
        case ErrorCode::DecryptionFailed:
            return http::status::internal_server_error;
        case ErrorCode::NotImplemented:
            return http::status::not_implemented;
    }
    return http::status::internal_server_error;
}

}  // namespace

std::string make_request_id() {
    thread_local std::mt19937 generator{std::random_device{}()};
    std::uniform_int_distribution<int> digits(0, 15);
    static constexpr char kHex[] = "0123456789abcdef";
    std::string id = "req-";
    id.reserve(12);
    for (int i = 0; i < 8; ++i) {
        id.push_back(kHex[digits(generator)]);
    }
    return id;
}

std::optional<std::string> supplied_request_id(const http::fields& fields) {
    const auto it = fields.find(kRequestIdHeader);
    if (it == fields.end()) {
        return std::nullopt;
    }
    std::string value(it->value());
    trim_in_place(value);
    if (value.empty() || value.size() > 128) {
        throw ApiError(ErrorCode::BadRequest, "X-Request-Id must be between 1 and 128 characters.");
    }
    return value;
}

HttpResponse make_json_response(http::status status, boost::json::value body) {
    HttpResponse response;
    response.result(status);
    response.set(http::field::content_type, "application/json");
    response.body() = boost::json::serialize(body);
    return response;
}

HttpResponse make_error_response(const ApiError& error, std::string_view request_id) {
    boost::json::object body;
    body["code"] = error_code_string(error.code());
    body["message"] = error.message();
    body["requestId"] = std::string(request_id);
    auto response = make_json_response(http_status_for(error.code()), std::move(body));
    response.set(kRequestIdHeader, std::string(request_id));
    return response;
}

void finalize_response(HttpResponse& response, unsigned version, bool keep_alive, std::string_view request_id) {
    response.version(version);
    response.keep_alive(keep_alive);
    response.set(http::field::server, kServerName);
    if (response.find(kRequestIdHeader) == response.end()) {
        response.set(kRequestIdHeader, std::string(request_id));
    }
    response.prepare_payload();
}

HttpResponse make_payload_too_large_response(std::string_view request_id, unsigned version, std::int64_t max_bytes) {
    const ApiError error(
        ErrorCode::PayloadTooLarge,
        "Uploaded file exceeds the maximum allowed size of " + std::to_string(max_bytes) + " bytes.");
    auto response = make_error_response(error, request_id);
    finalize_response(response, version, false, request_id);
    return response;
}

}  // namespace fileserver
