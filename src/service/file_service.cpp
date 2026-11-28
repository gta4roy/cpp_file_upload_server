#include "service/file_service.hpp"

#include "encryption/aes_gcm.hpp"
#include "log.hpp"
#include "model/api_error.hpp"
#include "storage/file_storage.hpp"
#include "storage/metadata_repository.hpp"

#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

namespace fileserver {
namespace {

std::string utc_now_iso8601() {
    using clock = std::chrono::system_clock;
    const auto now = clock::now();
    const std::time_t seconds = clock::to_time_t(now);
    std::tm tm{};
    gmtime_r(&seconds, &tm);
    std::ostringstream output;
    output << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    return output.str();
}

std::string load_key_hex(const AppConfig& config) {
    const char* value = std::getenv(config.encryption.key_environment_variable.c_str());
    if (value == nullptr) {
        return {};
    }
    return std::string(value);
}

class SqliteFileService final : public FileService {
public:
    explicit SqliteFileService(AppConfig config)
        : config_(std::move(config)),
          storage_(config_.storage.directory),
          repository_(config_.database.path),
          cipher_(load_key_hex(config_)) {
        storage_.ensure_directories();
    }

    FileMetadata upload(const UploadRequest& request) override {
        if (request.original_filename.empty()) {
            throw ApiError(ErrorCode::BadRequest, "Uploaded filename must not be empty.");
        }
        if (static_cast<std::int64_t>(request.content.size()) > config_.storage.max_file_size_bytes) {
            throw ApiError(ErrorCode::PayloadTooLarge,
                           "Uploaded file exceeds the maximum allowed size of " +
                               std::to_string(config_.storage.max_file_size_bytes) + " bytes.");
        }
        if (request.encrypt && !cipher_.has_key()) {
            throw ApiError(ErrorCode::BadRequest, "Encryption key is not configured on this server.");
        }

        boost::uuids::random_generator generate;
        const std::string file_id = boost::uuids::to_string(generate());
        const std::string stored_filename = file_id;

        std::vector<std::uint8_t> bytes_to_store = request.content;
        if (request.encrypt) {
            bytes_to_store = cipher_.encrypt(request.content);
        }

        std::filesystem::path final_path;
        bool stored = false;
        try {
            final_path = storage_.store_bytes(stored_filename, bytes_to_store);
            stored = true;

            StoredFileRecord record;
            record.public_metadata.id = file_id;
            record.public_metadata.name = request.original_filename;
            record.public_metadata.size = static_cast<std::int64_t>(request.content.size());
            record.public_metadata.content_type = request.content_type.empty()
                                                      ? "application/octet-stream"
                                                      : request.content_type;
            record.public_metadata.encrypted = request.encrypt;
            record.public_metadata.uploaded_at = utc_now_iso8601();
            record.stored_filename = stored_filename;
            record.storage_path = final_path.string();
            repository_.save(record);

            log_info("Stored file id=" + file_id + " encrypted=" +
                     (request.encrypt ? std::string("true") : std::string("false")) +
                     " size=" + std::to_string(record.public_metadata.size));
            return record.public_metadata;
        } catch (const ApiError&) {
            if (stored) {
                storage_.delete_stored(stored_filename);
            }
            throw;
        } catch (const std::exception& ex) {
            if (stored) {
                storage_.delete_stored(stored_filename);
            }
            log_error(std::string("upload failed: ") + ex.what());
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
    }

    FileListPage list_files(int limit, int offset) override {
        try {
            return repository_.list(limit, offset);
        } catch (const ApiError&) {
            throw;
        } catch (const std::exception& ex) {
            log_error(std::string("Failed to list files: ") + ex.what());
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
    }

    void delete_file(std::string_view file_id) override {
        // Look up metadata, remove the physical file, then delete the DB row so
        // a successful response does not leave orphaned metadata.
        std::optional<StoredFileRecord> record;
        try {
            record = repository_.find_by_id(file_id);
        } catch (const ApiError&) {
            throw;
        } catch (const std::exception& ex) {
            log_error(std::string("Failed to load metadata for delete id=") + std::string(file_id) +
                      ": " + ex.what());
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }

        if (!record) {
            throw ApiError(ErrorCode::FileNotFound, "The requested file does not exist.");
        }

        storage_.delete_stored_strict(record->stored_filename);

        bool removed = false;
        try {
            removed = repository_.remove(file_id);
        } catch (const ApiError&) {
            throw;
        } catch (const std::exception& ex) {
            log_error(std::string("Metadata delete failed after file removal id=") +
                      std::string(file_id) + ": " + ex.what());
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }

        if (!removed) {
            // Race: another request removed the row after our find_by_id.
            throw ApiError(ErrorCode::FileNotFound, "The requested file does not exist.");
        }

        log_info("Deleted file id=" + std::string(file_id));
    }

    StoredFile download_file(std::string_view file_id) override {
        std::optional<StoredFileRecord> record;
        try {
            record = repository_.find_by_id(file_id);
        } catch (const ApiError&) {
            throw;
        } catch (const std::exception& ex) {
            log_error(std::string("Failed to load metadata for download id=") + std::string(file_id) +
                      ": " + ex.what());
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }

        if (!record) {
            throw ApiError(ErrorCode::FileNotFound, "The requested file does not exist.");
        }

        StoredFile stored;
        stored.metadata = record->public_metadata;
        stored.storage_path = record->storage_path;

        const auto on_disk = storage_.read_stored(record->stored_filename);
        if (record->public_metadata.encrypted) {
            if (!cipher_.has_key()) {
                throw ApiError(ErrorCode::InternalError,
                               "An unexpected error occurred while processing the request.");
            }
            stored.content = cipher_.decrypt(on_disk);
            if (static_cast<std::int64_t>(stored.content.size()) != record->public_metadata.size) {
                log_warn("Decrypted size mismatch id=" + std::string(file_id) + " expected=" +
                         std::to_string(record->public_metadata.size) + " actual=" +
                         std::to_string(stored.content.size()));
            }
        } else {
            stored.content = on_disk;
        }
        return stored;
    }

private:
    AppConfig config_;
    FileStorage storage_;
    MetadataRepository repository_;
    AesGcmCipher cipher_;
};

}  // namespace

std::unique_ptr<FileService> make_file_service(const AppConfig& config) {
    return std::make_unique<SqliteFileService>(config);
}

}  // namespace fileserver
