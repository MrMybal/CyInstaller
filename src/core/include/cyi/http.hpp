#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

// Hosts allowed for application files (docs/09-security.md §1).
const std::vector<std::string>& github_hosts();

struct DownloadOptions {
    // Every URL, including each redirect, must be HTTPS and on one of these hosts.
    // Empty = any HTTPS host.
    std::vector<std::string> allowed_hosts;
    // (bytes received, total bytes or 0 if unknown). Return false to cancel.
    std::function<bool(uint64_t, uint64_t)> progress;
    int max_redirects = 10;
};

struct HttpTextResponse {
    int         status = 0;   // 200, 304 (not modified), 404...
    std::string body;
    std::string etag;
};

class HttpClient {
public:
    virtual ~HttpClient() = default;

    // Downloads to "<destination>.part" then renames it. Throws cyi::Error(NetworkError / Cancelled).
    virtual void download(const std::string& url, const fs::path& destination, const DownloadOptions& options) = 0;

    // GET returning the body as text (API calls). Any final status is returned, including 304 and 404;
    // only transport failures throw.
    virtual HttpTextResponse get_text(const std::string& url,
                                      const std::vector<std::pair<std::string, std::string>>& headers,
                                      const DownloadOptions& options) = 0;
};

std::unique_ptr<HttpClient> make_http_client();

// Parses "https://host[:port]/path" ; returns false if not an HTTPS URL.
bool parse_https_url(const std::string& url, std::string& host, std::string& path, int& port);

} // namespace cyi
