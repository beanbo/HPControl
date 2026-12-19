#pragma once

#include <cstdint>
#include <functional>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace hpc {

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    std::string content_type;
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
    int connect_timeout_ms = 2500;
    int receive_timeout_ms = 5000;
    std::string basic_user;
    std::string basic_pass;
    std::string cookie;
    std::function<void(size_t bytes_read, size_t total_bytes)> on_progress;
};

struct HttpResponse {
    bool ok = false;
    int status_code = 0;
    std::string body;
    std::string location_header;
    std::string content_type;
    std::string set_cookie;
    std::string error;
    double elapsed_ms = 0.0;
};

// Direct-LAN WinHTTP client (WINHTTP_ACCESS_TYPE_NO_PROXY so system proxies never hijack 192.168.x.x).
// Unauthenticated device probes can use self-signed certificates.
// Authenticated requests require validated HTTPS without redirects.
HttpResponse HttpSend(const HttpRequest& req, std::stop_token stop = {});

// Helper to resolve a relative Location header against a base endpoint URL.
std::string ResolveUrl(const std::string& baseUrl, const std::string& location);

}  // namespace hpc
