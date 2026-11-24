// Portable part of the HTTP client: allowed hosts and URL parsing (cyi/http.hpp).

#include "cyi/http.hpp"

#include "cyi/text.hpp"

namespace cyi {

const std::vector<std::string>& github_hosts()
{
    static const std::vector<std::string> hosts = {
        "github.com",
        "api.github.com",
        "objects.githubusercontent.com",
        "release-assets.githubusercontent.com",
    };
    return hosts;
}

bool parse_https_url(const std::string& url, std::string& host, std::string& path, int& port)
{
    static constexpr std::string_view scheme = "https://";
    if (url.size() <= scheme.size() || !iequals(std::string_view(url).substr(0, scheme.size()), scheme)) return false;
    const std::string rest      = url.substr(scheme.size());
    const size_t      slash     = rest.find('/');
    std::string       authority = rest.substr(0, slash);
    path                        = slash == std::string::npos ? "/" : rest.substr(slash);
    if (authority.empty() || authority.find('@') != std::string::npos) return false;   // no credentials in URLs
    port = 443;
    if (const size_t colon = authority.find(':'); colon != std::string::npos) {
        try {
            port = std::stoi(authority.substr(colon + 1));
        } catch (...) {
            return false;
        }
        authority = authority.substr(0, colon);
    }
    host = to_lower_ascii(authority);
    return !host.empty() && port > 0 && port < 65536;
}

} // namespace cyi
