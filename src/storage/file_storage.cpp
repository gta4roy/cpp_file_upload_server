#include "storage/file_storage.hpp"

#include "model/api_error.hpp"

#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>

#include <cerrno>
#include <fstream>
#include <system_error>

namespace fileserver {
namespace {

[[noreturn]] void throw_storage_os_error(const std::system_error& error) {
    if (error.code().value() == ENOSPC) {
        throw ApiError(ErrorCode::InsufficientStorage,
                       "Insufficient storage capacity to complete the upload.");
    }
    throw ApiError(ErrorCode::InternalError,
                   "An unexpected error occurred while processing the request.");
}

}  // namespace

FileStorage::FileStorage(std::filesystem::path storage_directory)
    : storage_directory_(std::filesystem::absolute(std::move(storage_directory)).lexically_normal()),
      temp_directory_((storage_directory_ / ".incoming").lexically_normal()) {}

void FileStorage::ensure_directories() const {
    std::error_code error;
    std::filesystem::create_directories(storage_directory_, error);
    if (error) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    std::filesystem::create_directories(temp_directory_, error);
    if (error) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
}

std::filesystem::path FileStorage::final_path_for(std::string_view stored_filename) const {
    if (stored_filename.empty() || stored_filename.find('/') != std::string_view::npos ||
        stored_filename.find('\\') != std::string_view::npos || stored_filename == "." ||
        stored_filename == ".." || stored_filename.find("..") != std::string_view::npos) {
        throw ApiError(ErrorCode::BadRequest, "Invalid stored filename.");
    }
    const auto path = (storage_directory_ / std::string(stored_filename)).lexically_normal();
    if (path.parent_path() != storage_directory_) {
        throw ApiError(ErrorCode::BadRequest, "Invalid stored filename.");
    }
    return path;
}

std::filesystem::path FileStorage::store_bytes(std::string_view stored_filename,
                                               const std::vector<std::uint8_t>& bytes) const {
    ensure_directories();
    const auto final_path = final_path_for(stored_filename);

    boost::uuids::random_generator generate;
    const auto temp_path =
        (temp_directory_ / ("upload-" + boost::uuids::to_string(generate()))).lexically_normal();

    try {
        {
            std::ofstream output(temp_path, std::ios::binary | std::ios::trunc);
            if (!output) {
                throw ApiError(ErrorCode::InternalError,
                               "An unexpected error occurred while processing the request.");
            }
            if (!bytes.empty()) {
                output.write(reinterpret_cast<const char*>(bytes.data()),
                             static_cast<std::streamsize>(bytes.size()));
            }
            if (!output) {
                std::error_code remove_error;
                std::filesystem::remove(temp_path, remove_error);
                throw ApiError(ErrorCode::InternalError,
                               "An unexpected error occurred while processing the request.");
            }
        }

        std::error_code error;
        std::filesystem::rename(temp_path, final_path, error);
        if (error) {
            std::error_code remove_error;
            std::filesystem::remove(temp_path, remove_error);
            throw_storage_os_error(std::system_error(error));
        }
        return final_path;
    } catch (const ApiError&) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        throw;
    } catch (const std::system_error& error) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        throw_storage_os_error(error);
    } catch (...) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        throw;
    }
}

void FileStorage::delete_stored(std::string_view stored_filename) const noexcept {
    try {
        const auto path = final_path_for(stored_filename);
        std::error_code error;
        std::filesystem::remove(path, error);
    } catch (...) {
        // Best-effort cleanup during rollback.
    }
}

void FileStorage::delete_stored_strict(std::string_view stored_filename) const {
    const auto path = final_path_for(stored_filename);
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        if (error) {
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
        return;
    }
    if (!std::filesystem::remove(path, error) || error) {
        if (!error) {
            return;
        }
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
}

std::filesystem::path FileStorage::resolve_stored(std::string_view stored_filename) const {
    const auto path = final_path_for(stored_filename);
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) {
        throw ApiError(ErrorCode::FileNotFound, "The requested file does not exist.");
    }
    return path;
}

std::vector<std::uint8_t> FileStorage::read_stored(std::string_view stored_filename) const {
    const auto path = resolve_stored(stored_filename);
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    input.seekg(0, std::ios::end);
    const auto size = input.tellg();
    if (size < 0) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    input.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size > 0) {
        input.read(reinterpret_cast<char*>(bytes.data()), size);
        if (!input) {
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
    }
    return bytes;
}

}  // namespace fileserver
