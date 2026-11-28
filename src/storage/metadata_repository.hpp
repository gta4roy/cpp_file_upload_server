#pragma once

#include "model/types.hpp"

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace fileserver {

struct StoredFileRecord {
    FileMetadata public_metadata;
    std::string stored_filename;
    std::string storage_path;
};

class MetadataRepository {
public:
    explicit MetadataRepository(std::filesystem::path database_path);
    ~MetadataRepository();

    MetadataRepository(const MetadataRepository&) = delete;
    MetadataRepository& operator=(const MetadataRepository&) = delete;

    void save(const StoredFileRecord& record);
    std::optional<StoredFileRecord> find_by_id(std::string_view file_id);
    FileListPage list(int limit, int offset);
    bool remove(std::string_view file_id);

private:
    std::filesystem::path database_path_;
    void* db_ = nullptr;  // sqlite3*
    std::mutex mutex_;

    void open();
    void migrate();
    void exec(const char* sql);
};

}  // namespace fileserver
