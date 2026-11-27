#include "config/app_config.hpp"
#include "http/http_server.hpp"

#include <filesystem>
#include <iostream>
#include <string>

namespace {

void print_usage(std::ostream& output) {
    output << "Usage: file_upload_server [config-file]\n"
              "\n"
              "Start the file upload and storage HTTP server.\n"
              "If config-file is omitted, config/server.json is used.\n";
}

std::filesystem::path default_config_path() {
    const std::filesystem::path local = "config/server.json";
    if (std::filesystem::exists(local)) {
        return local;
    }
    std::error_code error;
    const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) {
        const auto candidate = executable.parent_path().parent_path() / "config" / "server.json";
        if (std::filesystem::exists(candidate)) {
            return candidate;
        }
    }
    return local;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 2) {
            print_usage(std::cerr);
            return 1;
        }
        if (argc == 2) {
            const std::string argument = argv[1];
            if (argument == "-h" || argument == "--help") {
                print_usage(std::cout);
                return 0;
            }
        }

        const auto config_path = argc == 2 ? std::filesystem::path(argv[1]) : default_config_path();
        auto config = fileserver::AppConfig::load(config_path);
        fileserver::HttpServer server(std::move(config));
        return server.run();
    } catch (const std::exception& ex) {
        std::cerr << "[error] " << ex.what() << '\n';
        return 1;
    }
}
