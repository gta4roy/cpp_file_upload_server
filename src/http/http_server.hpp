#pragma once

#include "config/app_config.hpp"

namespace fileserver {

class HttpServer {
public:
    explicit HttpServer(AppConfig config);

    // Blocks until SIGINT or SIGTERM. Returns 0 after a clean shutdown.
    int run();

private:
    AppConfig config_;

    void prepare_directories() const;
};

}  // namespace fileserver
