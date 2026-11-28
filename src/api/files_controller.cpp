#include "api/files_controller.hpp"

#include "log.hpp"
#include "model/api_error.hpp"
#include "multipart/multipart_parser.hpp"

#include <boost/json.hpp>

#include <cctype>
#include <charconv>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fileserver {
namespace {

namespace http = boost::beast::http;

void trim_in_place(std::string& value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        value.clear();
        return;
    }
    const auto end = value.find_last_not_of(" \t\r\n");
    value = value.substr(begin, end - begin + 1);
}

std::string media_type_of(const Router::Request& request) {
    const auto it = request.find(http::field::content_type);
    if (it == request.end()) {
        return {};
    }
    std::string value(it->value());
    const auto semicolon = value.find(';');
    if (semicolon != std::string::npos) {
        value.resize(semicolon);
    }
    trim_in_place(value);
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

std::string content_type_header(const Router::Request& request) {
    const auto it = request.find(http::field::content_type);
    if (it == request.end()) {
        return {};
    }
    return std::string(it->value());
}

bool is_uuid(const std::string& value) {
    static const std::regex pattern(
        "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$",
        std::regex::ECMAScript | std::regex::optimize);
    return std::regex_match(value, pattern);
}

std::optional<int> parse_int(const std::string& text) {
    if (text.empty()) {
        return std::nullopt;
    }
    int value = 0;
    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        return std::nullopt;
    }
    return value;
}

const std::string& path_param(const RequestContext& context, std::string_view name) {
    const auto it = context.path_params.find(std::string(name));
    if (it == context.path_params.end() || it->second.empty()) {
        throw ApiError(ErrorCode::BadRequest, "Missing path parameter '" + std::string(name) + "'.");
    }
    return it->second;
}

int parse_limit(const RequestContext& context, const PaginationSettings& pagination) {
    const auto it = context.query.find("limit");
    if (it == context.query.end()) {
        return pagination.default_limit;
    }
    const auto parsed = parse_int(it->second);
    if (!parsed || *parsed < 1 || *parsed > pagination.max_limit) {
        throw ApiError(ErrorCode::BadRequest,
                       "Query parameter 'limit' must be an integer between 1 and " +
                           std::to_string(pagination.max_limit) + ".");
    }
    return *parsed;
}

int parse_offset(const RequestContext& context) {
    const auto it = context.query.find("offset");
    if (it == context.query.end()) {
        return 0;
    }
    const auto parsed = parse_int(it->second);
    if (!parsed || *parsed < 0) {
        throw ApiError(ErrorCode::BadRequest,
                       "Query parameter 'offset' must be an integer greater than or equal to 0.");
    }
    return *parsed;
}

boost::json::object to_json(const FileMetadata& file) {
    boost::json::object object;
    object["id"] = file.id;
    object["name"] = file.name;
    object["size"] = file.size;
    object["contentType"] = file.content_type;
    object["encrypted"] = file.encrypted;
    object["uploadedAt"] = file.uploaded_at;
    return object;
}

Router::Response json_body(http::status status, boost::json::value body) {
    Router::Response response;
    response.result(status);
    response.set(http::field::content_type, "application/json");
    response.body() = boost::json::serialize(std::move(body));
    return response;
}

}  // namespace

FilesController::FilesController(const AppConfig& config, FileService& service)
    : config_(config), service_(service) {}

void FilesController::register_routes(Router& router) const {
    router.add(http::verb::post, "/api/v1/files",
               [this](const Router::Request& request, const RequestContext& context) {
                   return upload(request, context);
               });
    router.add(http::verb::get, "/api/v1/files",
               [this](const Router::Request& request, const RequestContext& context) {
                   return list_files(request, context);
               });
    router.add(http::verb::delete_, "/api/v1/files/{fileId}",
               [this](const Router::Request& request, const RequestContext& context) {
                   return delete_file(request, context);
               });
    router.add(http::verb::get, "/api/v1/files/{fileId}/content",
               [this](const Router::Request& request, const RequestContext& context) {
                   return download_file(request, context);
               });
}

UploadRequest FilesController::parse_upload(const Router::Request& request) const {
    auto parsed = parse_multipart_upload(content_type_header(request), request.body());
    if (static_cast<std::int64_t>(parsed.content.size()) > config_.storage.max_file_size_bytes) {
        throw ApiError(ErrorCode::PayloadTooLarge,
                       "Uploaded file exceeds the maximum allowed size of " +
                           std::to_string(config_.storage.max_file_size_bytes) + " bytes.");
    }
    return parsed;
}

Router::Response FilesController::upload(const Router::Request& request, const RequestContext&) const {
    if (media_type_of(request) != "multipart/form-data") {
        throw ApiError(ErrorCode::UnsupportedMediaType, "Request must use multipart/form-data for file upload.");
    }
    const UploadRequest parsed = parse_upload(request);
    const FileMetadata metadata = service_.upload(parsed);

    auto response = json_body(http::status::created, to_json(metadata));
    response.set(http::field::location, "/api/v1/files/" + metadata.id);
    return response;
}

Router::Response FilesController::list_files(const Router::Request&, const RequestContext& context) const {
    const int limit = parse_limit(context, config_.pagination);
    const int offset = parse_offset(context);
    const FileListPage page = service_.list_files(limit, offset);

    boost::json::array files;
    files.reserve(page.files.size());
    for (const FileMetadata& file : page.files) {
        files.emplace_back(to_json(file));
    }

    boost::json::object body;
    body["total"] = page.total;
    body["limit"] = limit;
    body["offset"] = offset;
    body["files"] = std::move(files);
    return json_body(http::status::ok, std::move(body));
}

Router::Response FilesController::delete_file(const Router::Request&, const RequestContext& context) const {
    const std::string& file_id = path_param(context, "fileId");
    if (!is_uuid(file_id)) {
        throw ApiError(ErrorCode::BadRequest, "File ID must be a UUID.");
    }
    service_.delete_file(file_id);

    Router::Response response;
    response.result(http::status::no_content);
    return response;
}

Router::Response FilesController::stream_download(const StoredFile& stored) const {
    auto escape_filename = [](const std::string& name) {
        std::string escaped;
        escaped.reserve(name.size());
        for (char ch : name) {
            if (ch == '\\' || ch == '"') {
                escaped.push_back('\\');
            }
            escaped.push_back(ch);
        }
        return escaped;
    };

    Router::Response response;
    response.result(http::status::ok);
    response.set(http::field::content_type,
                 stored.metadata.content_type.empty() ? "application/octet-stream"
                                                      : stored.metadata.content_type);
    response.set(http::field::content_disposition,
                 "attachment; filename=\"" + escape_filename(stored.metadata.name) + "\"");
    response.body().assign(reinterpret_cast<const char*>(stored.content.data()), stored.content.size());
    // Content-Length is set by prepare_payload from the body size (plaintext size).
    return response;
}

Router::Response FilesController::download_file(const Router::Request&, const RequestContext& context) const {
    const std::string& file_id = path_param(context, "fileId");
    if (!is_uuid(file_id)) {
        throw ApiError(ErrorCode::BadRequest, "File ID must be a UUID.");
    }
    const StoredFile stored = service_.download_file(file_id);
    return stream_download(stored);
}

}  // namespace fileserver
