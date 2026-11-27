#include "http/router.hpp"

#include "http/responses.hpp"
#include "log.hpp"
#include "model/api_error.hpp"

#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace fileserver {
namespace {

namespace http = boost::beast::http;

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

std::string percent_decode(std::string_view input, bool plus_as_space) {
    std::string output;
    output.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        const char ch = input[i];
        if (ch == '%' && i + 2 < input.size()) {
            const int hi = hex_value(input[i + 1]);
            const int lo = hex_value(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                output.push_back(static_cast<char>((hi * 16) + lo));
                i += 2;
                continue;
            }
        }
        if (plus_as_space && ch == '+') {
            output.push_back(' ');
            continue;
        }
        output.push_back(ch);
    }
    return output;
}

std::vector<std::string> split_path(std::string_view path) {
    std::vector<std::string> parts;
    if (path.size() > 1 && path.back() == '/') {
        path.remove_suffix(1);
    }
    if (path.empty() || path == "/") {
        return parts;
    }
    std::size_t start = path.front() == '/' ? 1 : 0;
    while (start < path.size()) {
        const auto slash = path.find('/', start);
        const auto end = slash == std::string_view::npos ? path.size() : slash;
        parts.push_back(percent_decode(path.substr(start, end - start), false));
        if (slash == std::string_view::npos) {
            break;
        }
        start = slash + 1;
    }
    return parts;
}

std::unordered_map<std::string, std::string> parse_query(std::string_view query) {
    std::unordered_map<std::string, std::string> values;
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto part = query.substr(0, amp);
        if (amp == std::string_view::npos) {
            query = {};
        } else {
            query.remove_prefix(amp + 1);
        }
        if (part.empty()) {
            continue;
        }
        const auto eq = part.find('=');
        std::string_view key = part;
        std::string_view value;
        if (eq != std::string_view::npos) {
            key = part.substr(0, eq);
            value = part.substr(eq + 1);
        }
        values[percent_decode(key, true)] = percent_decode(value, true);
    }
    return values;
}

bool is_parameter(const std::string& segment) {
    return segment.size() >= 3 && segment.front() == '{' && segment.back() == '}';
}

bool path_matches(const std::vector<std::string>& pattern, const std::vector<std::string>& parts,
                  std::unordered_map<std::string, std::string>& params) {
    if (pattern.size() != parts.size()) {
        return false;
    }
    params.clear();
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (is_parameter(pattern[i])) {
            params.emplace(pattern[i].substr(1, pattern[i].size() - 2), parts[i]);
            continue;
        }
        if (pattern[i] != parts[i]) {
            return false;
        }
    }
    return true;
}

std::string target_for_log(std::string_view target) {
    std::string text(target);
    if (text.size() > 300) {
        text.resize(300);
        text.append("...");
    }
    return text;
}

}  // namespace

void Router::add(http::verb method, std::string pattern, Handler handler) {
    if (pattern.empty() || pattern.front() != '/') {
        throw std::invalid_argument("Route pattern must start with '/'");
    }
    Route route;
    route.method = method;
    route.segments = split_path(pattern);
    route.handler = std::move(handler);
    routes_.push_back(std::move(route));
}

Router::Response Router::dispatch(const Request& request) const {
    std::string request_id = make_request_id();
    Response response;
    try {
        if (const auto supplied = supplied_request_id(request)) {
            request_id = *supplied;
        }

        std::string_view target = request.target();
        const auto hash = target.find('#');
        if (hash != std::string_view::npos) {
            target = target.substr(0, hash);
        }
        std::string_view path = target;
        std::string_view query;
        const auto query_pos = target.find('?');
        if (query_pos != std::string_view::npos) {
            path = target.substr(0, query_pos);
            query = target.substr(query_pos + 1);
        }
        if (path.empty() || path.front() != '/') {
            throw ApiError(ErrorCode::BadRequest, "The request target is invalid.");
        }

        const auto parts = split_path(path);
        const auto query_values = parse_query(query);

        const Route* matched = nullptr;
        std::unordered_map<std::string, std::string> matched_params;
        std::vector<http::verb> allowed;
        for (const auto& route : routes_) {
            std::unordered_map<std::string, std::string> params;
            if (!path_matches(route.segments, parts, params)) {
                continue;
            }
            allowed.push_back(route.method);
            if (matched == nullptr && route.method == request.method()) {
                matched = &route;
                matched_params = std::move(params);
            }
        }

        if (matched == nullptr) {
            if (!allowed.empty()) {
                std::string allow;
                for (const auto method : allowed) {
                    if (!allow.empty()) {
                        allow += ", ";
                    }
                    allow += std::string(http::to_string(method));
                }
                response = make_error_response(
                    ApiError(ErrorCode::BadRequest, "HTTP method is not allowed for this endpoint."),
                    request_id);
                response.result(http::status::method_not_allowed);
                response.set(http::field::allow, allow);
            } else {
                throw ApiError(ErrorCode::FileNotFound, "The requested resource does not exist.");
            }
        } else {
            RequestContext context;
            context.request_id = request_id;
            context.path_params = std::move(matched_params);
            context.query = query_values;
            response = matched->handler(request, context);
        }
    } catch (const ApiError& error) {
        response = make_error_response(error, request_id);
    } catch (const std::exception& ex) {
        log_error(request_id + " " + ex.what());
        response = make_error_response(
            ApiError(ErrorCode::InternalError, "An unexpected error occurred while processing the request."),
            request_id);
    }

    finalize_response(response, request.version(), request.keep_alive(), request_id);
    log_info(request_id + " " + std::string(request.method_string()) + " " + target_for_log(request.target()) +
             " -> " + std::to_string(response.result_int()));
    return response;
}

}  // namespace fileserver
