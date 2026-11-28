#include "storage/metadata_repository.hpp"

#include "log.hpp"
#include "model/api_error.hpp"

#include <sqlite3.h>

#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fileserver {
namespace {

struct StmtFinalizer {
    void operator()(sqlite3_stmt* stmt) const noexcept {
        sqlite3_finalize(stmt);
    }
};

using StmtPtr = std::unique_ptr<sqlite3_stmt, StmtFinalizer>;

FileMetadata row_to_public(sqlite3_stmt* stmt) {
    FileMetadata metadata;
    metadata.id = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    metadata.name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
    metadata.size = sqlite3_column_int64(stmt, 3);
    metadata.content_type = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 4));
    metadata.encrypted = sqlite3_column_int(stmt, 5) != 0;
    metadata.uploaded_at = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 7));
    return metadata;
}

StoredFileRecord row_to_record(sqlite3_stmt* stmt) {
    StoredFileRecord record;
    record.public_metadata = row_to_public(stmt);
    record.stored_filename = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
    record.storage_path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 6));
    return record;
}

}  // namespace

MetadataRepository::MetadataRepository(std::filesystem::path database_path)
    : database_path_(std::move(database_path)) {
    open();
    migrate();
}

MetadataRepository::~MetadataRepository() {
    if (db_ != nullptr) {
        sqlite3_close(static_cast<sqlite3*>(db_));
        db_ = nullptr;
    }
}

void MetadataRepository::open() {
    if (database_path_.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(database_path_.parent_path(), error);
        if (error) {
            throw std::runtime_error("Could not create database directory: " + error.message());
        }
    }

    sqlite3* handle = nullptr;
    const int rc = sqlite3_open_v2(database_path_.string().c_str(), &handle,
                                  SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                                  nullptr);
    if (rc != SQLITE_OK) {
        const std::string message = handle != nullptr ? sqlite3_errmsg(handle) : "sqlite open failed";
        sqlite3_close(handle);
        throw std::runtime_error("Could not open metadata database: " + message);
    }
    db_ = handle;
    exec("PRAGMA journal_mode=WAL;");
    exec("PRAGMA synchronous=NORMAL;");
    exec("PRAGMA foreign_keys=ON;");
}

void MetadataRepository::migrate() {
    exec(R"SQL(
CREATE TABLE IF NOT EXISTS files (
  id TEXT PRIMARY KEY NOT NULL,
  original_filename TEXT NOT NULL,
  stored_filename TEXT NOT NULL UNIQUE,
  size_bytes INTEGER NOT NULL CHECK(size_bytes >= 0),
  content_type TEXT NOT NULL,
  encrypted INTEGER NOT NULL CHECK(encrypted IN (0, 1)),
  storage_path TEXT NOT NULL,
  uploaded_at TEXT NOT NULL
);
)SQL");
    exec("CREATE INDEX IF NOT EXISTS idx_files_uploaded_at ON files(uploaded_at);");
}

void MetadataRepository::exec(const char* sql) {
    char* error_message = nullptr;
    const int rc = sqlite3_exec(static_cast<sqlite3*>(db_), sql, nullptr, nullptr, &error_message);
    if (rc != SQLITE_OK) {
        std::string message = error_message != nullptr ? error_message : "sqlite exec failed";
        sqlite3_free(error_message);
        throw std::runtime_error(message);
    }
}

void MetadataRepository::save(const StoredFileRecord& record) {
    std::lock_guard<std::mutex> lock(mutex_);
    constexpr const char* sql =
        "INSERT INTO files (id, original_filename, stored_filename, size_bytes, content_type, "
        "encrypted, storage_path, uploaded_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?);";

    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(static_cast<sqlite3*>(db_), sql, -1, &raw, nullptr) != SQLITE_OK) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    StmtPtr stmt(raw);

    sqlite3_bind_text(stmt.get(), 1, record.public_metadata.id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.get(), 2, record.public_metadata.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.get(), 3, record.stored_filename.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.get(), 4, record.public_metadata.size);
    sqlite3_bind_text(stmt.get(), 5, record.public_metadata.content_type.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt.get(), 6, record.public_metadata.encrypted ? 1 : 0);
    sqlite3_bind_text(stmt.get(), 7, record.storage_path.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt.get(), 8, record.public_metadata.uploaded_at.c_str(), -1, SQLITE_TRANSIENT);

    const int rc = sqlite3_step(stmt.get());
    if (rc != SQLITE_DONE) {
        log_error(std::string("metadata insert failed: ") + sqlite3_errmsg(static_cast<sqlite3*>(db_)));
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
}

std::optional<StoredFileRecord> MetadataRepository::find_by_id(std::string_view file_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    constexpr const char* sql =
        "SELECT id, original_filename, stored_filename, size_bytes, content_type, encrypted, "
        "storage_path, uploaded_at FROM files WHERE id = ? LIMIT 1;";

    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(static_cast<sqlite3*>(db_), sql, -1, &raw, nullptr) != SQLITE_OK) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    StmtPtr stmt(raw);
    sqlite3_bind_text(stmt.get(), 1, std::string(file_id).c_str(), -1, SQLITE_TRANSIENT);

    const int rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_DONE) {
        return std::nullopt;
    }
    if (rc != SQLITE_ROW) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    return row_to_record(stmt.get());
}

FileListPage MetadataRepository::list(int limit, int offset) {
    std::lock_guard<std::mutex> lock(mutex_);
    FileListPage page;
    page.limit = limit;
    page.offset = offset;

    {
        constexpr const char* count_sql = "SELECT COUNT(*) FROM files;";
        sqlite3_stmt* raw = nullptr;
        if (sqlite3_prepare_v2(static_cast<sqlite3*>(db_), count_sql, -1, &raw, nullptr) != SQLITE_OK) {
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
        StmtPtr stmt(raw);
        if (sqlite3_step(stmt.get()) != SQLITE_ROW) {
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
        page.total = sqlite3_column_int64(stmt.get(), 0);
    }

    constexpr const char* sql =
        "SELECT id, original_filename, stored_filename, size_bytes, content_type, encrypted, "
        "storage_path, uploaded_at FROM files ORDER BY uploaded_at DESC, id DESC LIMIT ? OFFSET ?;";
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(static_cast<sqlite3*>(db_), sql, -1, &raw, nullptr) != SQLITE_OK) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    StmtPtr stmt(raw);
    sqlite3_bind_int(stmt.get(), 1, limit);
    sqlite3_bind_int(stmt.get(), 2, offset);

    while (true) {
        const int rc = sqlite3_step(stmt.get());
        if (rc == SQLITE_DONE) {
            break;
        }
        if (rc != SQLITE_ROW) {
            throw ApiError(ErrorCode::InternalError,
                           "An unexpected error occurred while processing the request.");
        }
        page.files.push_back(row_to_public(stmt.get()));
    }
    return page;
}

bool MetadataRepository::remove(std::string_view file_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    constexpr const char* sql = "DELETE FROM files WHERE id = ?;";
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(static_cast<sqlite3*>(db_), sql, -1, &raw, nullptr) != SQLITE_OK) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    StmtPtr stmt(raw);
    sqlite3_bind_text(stmt.get(), 1, std::string(file_id).c_str(), -1, SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt.get());
    if (rc != SQLITE_DONE) {
        throw ApiError(ErrorCode::InternalError,
                       "An unexpected error occurred while processing the request.");
    }
    return sqlite3_changes(static_cast<sqlite3*>(db_)) > 0;
}

}  // namespace fileserver
