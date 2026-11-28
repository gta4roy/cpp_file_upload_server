#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fileserver {

// Public file metadata. Storage path and the server-generated filename stay
// off this type so they cannot be copied into an API response by accident.
struct FileMetadata {
    std::string id;
    std::string name;
    std::int64_t size = 0;
    std::string content_type;
    bool encrypted = false;
    std::string uploaded_at;
};

struct FileListPage {
    std::int64_t total = 0;
    int limit = 0;
    int offset = 0;
    std::vector<FileMetadata> files;
};

// Fields extracted from POST /api/v1/files.
// content holds the uploaded file bytes from the multipart "file" part.
struct UploadRequest {
    std::string original_filename;
    std::string content_type;
    bool encrypt = false;
    std::vector<std::uint8_t> content;
};

// Internal download handle.
// storage_path is for the server only and must never appear in an API response.
// content always holds the plaintext bytes to return to the client.
struct StoredFile {
    FileMetadata metadata;
    std::string storage_path;
    std::vector<std::uint8_t> content;
};

}  // namespace fileserver
