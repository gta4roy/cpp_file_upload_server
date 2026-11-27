#include "service/file_service.hpp"

#include "model/api_error.hpp"

namespace fileserver {
namespace {

class UnimplementedFileService final : public FileService {
public:
    FileMetadata upload(const UploadRequest&) override {
        throw ApiError(ErrorCode::NotImplemented, "uploadFile is not implemented yet.");
    }

    FileListPage list_files(int, int) override {
        throw ApiError(ErrorCode::NotImplemented, "listFiles is not implemented yet.");
    }

    void delete_file(std::string_view) override {
        throw ApiError(ErrorCode::NotImplemented, "deleteFile is not implemented yet.");
    }

    StoredFile download_file(std::string_view) override {
        throw ApiError(ErrorCode::NotImplemented, "downloadFile is not implemented yet.");
    }
};

}  // namespace

std::unique_ptr<FileService> make_file_service(const AppConfig&) {
    return std::make_unique<UnimplementedFileService>();
}

}  // namespace fileserver
