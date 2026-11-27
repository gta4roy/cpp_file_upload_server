#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace fileserver {

// Codes match the OpenAPI ErrorResponse enum, plus NOT_IMPLEMENTED which is
// returned only while a route is still a template.
enum class ErrorCode {
    BadRequest,
    FileNotFound,
    PayloadTooLarge,
    UnsupportedMediaType,
    InternalError,
    InsufficientStorage,
    DecryptionFailed,
    NotImplemented,
};

inline const char* error_code_string(ErrorCode code) {
    switch (code) {
        case ErrorCode::BadRequest:
            return "BAD_REQUEST";
        case ErrorCode::FileNotFound:
            return "FILE_NOT_FOUND";
        case ErrorCode::PayloadTooLarge:
            return "PAYLOAD_TOO_LARGE";
        case ErrorCode::UnsupportedMediaType:
            return "UNSUPPORTED_MEDIA_TYPE";
        case ErrorCode::InternalError:
            return "INTERNAL_ERROR";
        case ErrorCode::InsufficientStorage:
            return "INSUFFICIENT_STORAGE";
        case ErrorCode::DecryptionFailed:
            return "DECRYPTION_FAILED";
        case ErrorCode::NotImplemented:
            return "NOT_IMPLEMENTED";
    }
    return "INTERNAL_ERROR";
}

class ApiError : public std::runtime_error {
public:
    ApiError(ErrorCode code, std::string message)
        : std::runtime_error(message), code_(code), message_(std::move(message)) {}

    ErrorCode code() const noexcept {
        return code_;
    }

    const std::string& message() const noexcept {
        return message_;
    }

private:
    ErrorCode code_;
    std::string message_;
};

}  // namespace fileserver
