#pragma once

#include "config/app_config.hpp"
#include "http/router.hpp"
#include "service/file_service.hpp"

namespace fileserver {

class FilesController {
public:
    // config and service must outlive the controller.
    FilesController(const AppConfig& config, FileService& service);

    void register_routes(Router& router) const;

private:
    Router::Response upload(const Router::Request& request, const RequestContext& context) const;
    Router::Response list_files(const Router::Request& request, const RequestContext& context) const;
    Router::Response delete_file(const Router::Request& request, const RequestContext& context) const;
    Router::Response download_file(const Router::Request& request, const RequestContext& context) const;

    UploadRequest parse_upload(const Router::Request& request) const;
    Router::Response stream_download(const StoredFile& stored) const;

    const AppConfig& config_;
    FileService& service_;
};

}  // namespace fileserver
