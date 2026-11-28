#include "multipart/multipart_parser.hpp"

#include "model/api_error.hpp"

#include <cctype>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fileserver {
namespace {

void trim_in_place(std::string& value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        value.clear();
        return;
    }
    const auto end = value.find_last_not_of(" \t\r\n");
    value = value.substr(begin, end - begin + 1);
}

std::string to_lower(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

std::optional<std::string> extract_boundary(std::string_view content_type) {
    const auto lower = to_lower(std::string(content_type));
    if (lower.find("multipart/form-data") == std::string::npos) {
        return std::nullopt;
    }
    constexpr std::string_view key = "boundary=";
    const auto pos = lower.find(key);
    if (pos == std::string::npos) {
        return std::nullopt;
    }
    std::string_view raw = content_type.substr(pos + key.size());
    if (raw.empty()) {
        return std::nullopt;
    }
    if (raw.front() == '"' || raw.front() == '\'') {
        const char quote = raw.front();
        raw.remove_prefix(1);
        const auto end = raw.find(quote);
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        return std::string(raw.substr(0, end));
    }
    const auto end = raw.find_first_of(" \t;");
    return std::string(raw.substr(0, end));
}

std::string_view header_value(std::string_view headers, std::string_view name) {
    std::size_t start = 0;
    while (start < headers.size()) {
        const auto line_end = headers.find("\r\n", start);
        const auto end = line_end == std::string_view::npos ? headers.size() : line_end;
        std::string_view line = headers.substr(start, end - start);
        if (line_end == std::string_view::npos) {
            start = headers.size();
        } else {
            start = line_end + 2;
        }
        const auto colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        std::string header_name = to_lower(std::string(line.substr(0, colon)));
        trim_in_place(header_name);
        if (header_name != name) {
            continue;
        }
        std::string_view value = line.substr(colon + 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
            value.remove_prefix(1);
        }
        return value;
    }
    return {};
}

std::optional<std::string> disposition_param(std::string_view disposition, std::string_view key) {
    const std::string needle = std::string(key) + "=";
    const auto lower = to_lower(std::string(disposition));
    std::size_t pos = 0;
    while ((pos = lower.find(needle, pos)) != std::string::npos) {
        if (pos > 0) {
            const char before = lower[pos - 1];
            if (before != ';' && before != ' ' && before != '\t') {
                pos += needle.size();
                continue;
            }
        }
        std::string_view raw = disposition.substr(pos + needle.size());
        if (raw.empty()) {
            return std::nullopt;
        }
        if (raw.front() == '"' ) {
            raw.remove_prefix(1);
            std::string value;
            for (std::size_t i = 0; i < raw.size(); ++i) {
                if (raw[i] == '\\' && i + 1 < raw.size()) {
                    value.push_back(raw[i + 1]);
                    ++i;
                    continue;
                }
                if (raw[i] == '"') {
                    return value;
                }
                value.push_back(raw[i]);
            }
            return std::nullopt;
        }
        const auto end = raw.find_first_of(" \t;");
        return std::string(raw.substr(0, end));
    }
    return std::nullopt;
}

bool parse_encrypt_flag(std::string_view raw) {
    std::string value(raw);
    trim_in_place(value);
    value = to_lower(std::move(value));
    if (value.empty()) {
        return false;
    }
    if (value == "true" || value == "1" || value == "yes" || value == "on") {
        return true;
    }
    if (value == "false" || value == "0" || value == "no" || value == "off") {
        return false;
    }
    throw ApiError(ErrorCode::BadRequest, "Invalid encryption parameter. Expected a boolean value.");
}

std::string normalize_filename(std::string_view raw) {
    std::string value(raw);
    trim_in_place(value);
    if (value.empty()) {
        throw ApiError(ErrorCode::BadRequest, "Uploaded filename must not be empty.");
    }
    for (char& ch : value) {
        if (ch == '\\') {
            ch = '/';
        }
    }
    const auto slash = value.find_last_of('/');
    if (slash != std::string::npos) {
        value = value.substr(slash + 1);
    }
    trim_in_place(value);
    if (value.empty() || value == "." || value == "..") {
        throw ApiError(ErrorCode::BadRequest, "Uploaded filename must not be empty.");
    }
    if (value.size() > 255) {
        value.resize(255);
    }
    return value;
}

struct MultipartPart {
    std::string name;
    std::optional<std::string> filename;
    std::string content_type;
    std::string body;
};

std::vector<MultipartPart> split_parts(std::string_view body, const std::string& boundary) {
    const std::string delimiter = "--" + boundary;
    const std::string close_delimiter = delimiter + "--";

    auto starts_with = [](std::string_view text, std::string_view prefix) {
        return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
    };

    std::size_t cursor = 0;
    if (starts_with(body, "\r\n")) {
        cursor = 2;
    }

    std::vector<MultipartPart> parts;
    while (cursor < body.size()) {
        if (!starts_with(body.substr(cursor), delimiter)) {
            throw ApiError(ErrorCode::BadRequest, "Malformed multipart body.");
        }
        cursor += delimiter.size();
        if (starts_with(body.substr(cursor), "--")) {
            break;
        }
        if (!starts_with(body.substr(cursor), "\r\n")) {
            throw ApiError(ErrorCode::BadRequest, "Malformed multipart body.");
        }
        cursor += 2;

        const auto header_end = body.find("\r\n\r\n", cursor);
        if (header_end == std::string_view::npos) {
            throw ApiError(ErrorCode::BadRequest, "Malformed multipart body.");
        }
        const std::string_view headers = body.substr(cursor, header_end - cursor);
        cursor = header_end + 4;

        const auto next = body.find("\r\n" + delimiter, cursor);
        if (next == std::string_view::npos) {
            throw ApiError(ErrorCode::BadRequest, "Malformed multipart body.");
        }
        const std::string_view part_body = body.substr(cursor, next - cursor);
        cursor = next + 2;

        const std::string_view disposition = header_value(headers, "content-disposition");
        if (disposition.empty()) {
            throw ApiError(ErrorCode::BadRequest, "Multipart part is missing Content-Disposition.");
        }
        const auto name = disposition_param(disposition, "name");
        if (!name || name->empty()) {
            throw ApiError(ErrorCode::BadRequest, "Multipart part is missing a name.");
        }

        MultipartPart part;
        part.name = *name;
        part.filename = disposition_param(disposition, "filename");
        const std::string_view type = header_value(headers, "content-type");
        part.content_type = type.empty() ? "application/octet-stream" : std::string(type);
        part.body.assign(part_body.begin(), part_body.end());
        parts.push_back(std::move(part));

        if (starts_with(body.substr(cursor), close_delimiter)) {
            break;
        }
    }
    return parts;
}

}  // namespace

UploadRequest parse_multipart_upload(std::string_view content_type_header, std::string_view body) {
    if (body.empty()) {
        throw ApiError(ErrorCode::BadRequest, "The request must include a multipart body with a file field.");
    }
    const auto boundary = extract_boundary(content_type_header);
    if (!boundary || boundary->empty()) {
        throw ApiError(ErrorCode::BadRequest, "multipart/form-data boundary is missing.");
    }

    const auto parts = split_parts(body, *boundary);
    const MultipartPart* file_part = nullptr;
    bool encrypt = false;
    bool encrypt_seen = false;

    for (const MultipartPart& part : parts) {
        if (part.name == "file") {
            if (file_part != nullptr) {
                throw ApiError(ErrorCode::BadRequest, "Only one file may be uploaded per request.");
            }
            file_part = &part;
            continue;
        }
        if (part.name == "encrypt") {
            if (encrypt_seen) {
                throw ApiError(ErrorCode::BadRequest, "encrypt may only be provided once.");
            }
            encrypt = parse_encrypt_flag(part.body);
            encrypt_seen = true;
            continue;
        }
    }

    if (file_part == nullptr) {
        throw ApiError(ErrorCode::BadRequest, "Missing required file parameter.");
    }
    if (!file_part->filename) {
        throw ApiError(ErrorCode::BadRequest, "Uploaded filename must not be empty.");
    }

    UploadRequest request;
    request.original_filename = normalize_filename(*file_part->filename);
    request.content_type = file_part->content_type;
    if (request.content_type.empty()) {
        request.content_type = "application/octet-stream";
    }
    if (request.content_type.size() > 255) {
        throw ApiError(ErrorCode::BadRequest, "Content type is too long.");
    }
    request.encrypt = encrypt;
    request.content.assign(file_part->body.begin(), file_part->body.end());
    return request;
}

}  // namespace fileserver
