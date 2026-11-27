#pragma once

#include "model/api_error.hpp"

#include <boost/beast/http.hpp>
#include <boost/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fileserver {

namespace http = boost::beast::http;

using HttpResponse = http::response<http::string_body>;

std::string make_request_id();

// Empty when the header is absent. Throws ApiError when the header is present
// but outside the 1..128 character contract.
std::optional<std::string> supplied_request_id(const http::fields& fields);

HttpResponse make_json_response(http::status status, boost::json::value body);

HttpResponse make_error_response(const ApiError& error, std::string_view request_id);

void finalize_response(HttpResponse& response, unsigned version, bool keep_alive, std::string_view request_id);

HttpResponse make_payload_too_large_response(std::string_view request_id, unsigned version, std::int64_t max_bytes);

}  // namespace fileserver
