#pragma once

#include "config/app_config.hpp"
#include "model/types.hpp"

#include <memory>
#include <string_view>

namespace fileserver {

// Storage, metadata, and encryption boundary.
// Methods may run on more than one request thread at the same time.
// Failures are reported with ApiError.
//
// upload stores one file and returns public metadata.
// list_files applies limit and offset and sets total to the full file count.
// delete_file removes the stored bytes and the metadata row together.
// download_file locates the file. The HTTP layer streams the bytes and
// decrypts them when metadata.encrypted is true. storage_path must never be
// placed in a response.
class FileService {
public:
    FileService() = default;
    virtual ~FileService() = default;

    FileService(const FileService&) = delete;
    FileService& operator=(const FileService&) = delete;

    virtual FileMetadata upload(const UploadRequest& request) = 0;
    virtual FileListPage list_files(int limit, int offset) = 0;
    virtual void delete_file(std::string_view file_id) = 0;
    virtual StoredFile download_file(std::string_view file_id) = 0;
};

// Replace the body of this function with the SQLite / filesystem / AES-256-GCM
// implementation. config carries the storage directory, database path, and the
// name of the environment variable that holds the encryption key.
std::unique_ptr<FileService> make_file_service(const AppConfig& config);

}  // namespace fileserver
