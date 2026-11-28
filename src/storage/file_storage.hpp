#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fileserver {

class FileStorage {
public:
    explicit FileStorage(std::filesystem::path storage_directory);

    void ensure_directories() const;

    // Write bytes to a temp file under the storage tree, then atomically move
    // them to storage_directory / stored_filename. Returns the final absolute path.
    std::filesystem::path store_bytes(std::string_view stored_filename,
                                      const std::vector<std::uint8_t>& bytes) const;

    // Best-effort delete used for upload rollback. Never throws.
    void delete_stored(std::string_view stored_filename) const noexcept;

    // Delete a finalized stored file. Missing files are OK; other filesystem
    // errors raise ApiError without exposing the path.
    void delete_stored_strict(std::string_view stored_filename) const;

    std::filesystem::path resolve_stored(std::string_view stored_filename) const;

    // Read an entire stored file. Missing files raise FILE_NOT_FOUND.
    std::vector<std::uint8_t> read_stored(std::string_view stored_filename) const;

private:
    std::filesystem::path storage_directory_;
    std::filesystem::path temp_directory_;

    std::filesystem::path final_path_for(std::string_view stored_filename) const;
};

}  // namespace fileserver
