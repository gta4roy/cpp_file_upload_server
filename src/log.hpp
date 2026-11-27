#pragma once

#include <string_view>

namespace fileserver {

bool is_log_level(std::string_view level);
void set_log_level(std::string_view level);

void log_debug(std::string_view message);
void log_info(std::string_view message);
void log_warn(std::string_view message);
void log_error(std::string_view message);

}  // namespace fileserver
