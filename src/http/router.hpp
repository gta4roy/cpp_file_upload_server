#pragma once

#include "http/request_context.hpp"

#include <boost/beast/http.hpp>

#include <functional>
#include <string>
#include <vector>

namespace fileserver {

class Router {
public:
    using Request = boost::beast::http::request<boost::beast::http::string_body>;
    using Response = boost::beast::http::response<boost::beast::http::string_body>;
    using Handler = std::function<Response(const Request&, const RequestContext&)>;

    void add(boost::beast::http::verb method, std::string pattern, Handler handler);
    Response dispatch(const Request& request) const;

private:
    struct Route {
        boost::beast::http::verb method;
        std::vector<std::string> segments;
        Handler handler;
    };

    std::vector<Route> routes_;
};

}  // namespace fileserver
