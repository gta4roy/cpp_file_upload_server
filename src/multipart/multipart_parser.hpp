#pragma once

#include "model/types.hpp"

#include <string>
#include <string_view>

namespace fileserver {

// Parse multipart/form-data for POST /api/v1/files.
// Requires a part named "file" and accepts an optional "encrypt" field.
UploadRequest parse_multipart_upload(std::string_view content_type_header, std::string_view body);

}  // namespace fileserver
