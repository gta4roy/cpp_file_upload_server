#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

namespace fileserver {

inline constexpr std::string_view kRequestIdHeader = "X-Request-Id";

struct RequestContext {
    std::string request_id;
    std::unordered_map<std::string, std::string> path_params;
    std::unordered_map<std::string, std::string> query;
};

}  // namespace fileserver
