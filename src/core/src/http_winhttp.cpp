#include "cyi/http.hpp"

#include "cyi/version.hpp"
#include "win_util.hpp"

#include <winhttp.h>

#include <algorithm>
#include <cwchar>
#include <fstream>
#include <memory>
#include <vector>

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
    port = INTERNET_DEFAULT_HTTPS_PORT;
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

namespace {

class Internet {
public:
    explicit Internet(HINTERNET h = nullptr) noexcept : h_(h) {}
    Internet(const Internet&)            = delete;
    Internet& operator=(const Internet&) = delete;
    Internet(Internet&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    Internet& operator=(Internet&& o) noexcept
    {
        if (this != &o) {
            if (h_) WinHttpCloseHandle(h_);
            h_ = std::exchange(o.h_, nullptr);
        }
        return *this;
    }
    ~Internet()
    {
        if (h_) WinHttpCloseHandle(h_);
    }
    HINTERNET get() const noexcept { return h_; }
    explicit operator bool() const noexcept { return h_ != nullptr; }

private:
    HINTERNET h_;
};

[[noreturn]] void throw_net(const std::string& what) { win::throw_error(what, GetLastError(), ExitCode::NetworkError); }

std::wstring query_header_string(HINTERNET req, DWORD info)
{
    DWORD size = 0;
    WinHttpQueryHeaders(req, info, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(req, info, WINHTTP_HEADER_NAME_BY_INDEX, value.data(), &size, WINHTTP_NO_HEADER_INDEX))
        return {};
    value.resize(size / sizeof(wchar_t));
    return value;
}

// An answered request (redirects already followed).
struct Response {
    Internet connect;
    Internet request;
    DWORD    status = 0;
};

class WinHttpClient final : public HttpClient {
public:
    WinHttpClient()
    {
        const std::wstring agent = L"CyInstaller/" + widen(kEngineVersion);
        session_ = Internet(WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session_)
            session_ = Internet(WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                            WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session_) throw_net("cannot initialize WinHTTP");

        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
        protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
        if (!WinHttpSetOption(session_.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
            protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;   // TLS 1.3 unsupported on this Windows build
            WinHttpSetOption(session_.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        }
        WinHttpSetTimeouts(session_.get(), 15000, 15000, 30000, 60000);
    }

    void download(const std::string& url, const fs::path& destination, const DownloadOptions& options) override
    {
        Response r = open(url, {}, options);
        if (r.status != 200) throw Error(ExitCode::NetworkError, "HTTP " + std::to_string(r.status) + " for " + url);
        receive_file(r.request.get(), destination, options);
    }

    HttpTextResponse get_text(const std::string& url, const std::vector<std::pair<std::string, std::string>>& headers,
                              const DownloadOptions& options) override
    {
        Response         r = open(url, headers, options);
        HttpTextResponse out;
        out.status = static_cast<int>(r.status);
        out.etag   = narrow(query_header_string(r.request.get(), WINHTTP_QUERY_ETAG));
        if (r.status == 304) return out;
        std::vector<char> buf(1 << 16);
        while (true) {
            DWORD read = 0;
            if (!WinHttpReadData(r.request.get(), buf.data(), static_cast<DWORD>(buf.size()), &read))
                throw_net("download interrupted");
            if (read == 0) break;
            out.body.append(buf.data(), read);
            if (out.body.size() > (64u << 20)) throw Error(ExitCode::NetworkError, "response too large: " + url);
        }
        return out;
    }

private:
    Response open(const std::string& start_url, const std::vector<std::pair<std::string, std::string>>& headers,
                  const DownloadOptions& options)
    {
        std::string url = start_url;
        for (int hop = 0; hop <= options.max_redirects; ++hop) {
            std::string host, path;
            int         port = 0;
            if (!parse_https_url(url, host, path, port)) throw Error(ExitCode::NetworkError, "refusing non-HTTPS URL: " + url);
            if (!options.allowed_hosts.empty() &&
                std::none_of(options.allowed_hosts.begin(), options.allowed_hosts.end(),
                             [&](const std::string& h) { return iequals(h, host); }))
                throw Error(ExitCode::NetworkError, "refusing download from untrusted host: " + host);

            Response r;
            r.connect = Internet(WinHttpConnect(session_.get(), widen(host).c_str(), static_cast<INTERNET_PORT>(port), 0));
            if (!r.connect) throw_net("cannot connect to " + host);
            r.request = Internet(WinHttpOpenRequest(r.connect.get(), L"GET", widen(path).c_str(), nullptr,
                                                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
            if (!r.request) throw_net("cannot create request for " + url);

            DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;   // redirects are validated manually
            WinHttpSetOption(r.request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

            std::wstring extra;
            if (hop == 0)   // headers (If-None-Match, Accept) are for the first host only
                for (const auto& [k, v] : headers) extra += widen(k) + L": " + widen(v) + L"\r\n";
            if (!WinHttpSendRequest(r.request.get(), extra.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extra.c_str(),
                                    extra.empty() ? 0 : static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
                !WinHttpReceiveResponse(r.request.get(), nullptr))
                throw_net("request failed for " + url);

            DWORD size = sizeof(r.status);
            WinHttpQueryHeaders(r.request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &r.status, &size, WINHTTP_NO_HEADER_INDEX);

            if (r.status == 301 || r.status == 302 || r.status == 303 || r.status == 307 || r.status == 308) {
                std::string location = narrow(query_header_string(r.request.get(), WINHTTP_QUERY_LOCATION));
                if (location.empty()) throw Error(ExitCode::NetworkError, "redirect without location from " + url);
                if (location.front() == '/') location = "https://" + host + location;
                url = location;
                continue;
            }
            return r;
        }
        throw Error(ExitCode::NetworkError, "too many redirects for " + start_url);
    }

    static void receive_file(HINTERNET req, const fs::path& destination, const DownloadOptions& options)
    {
        uint64_t total = 0;
        if (const std::wstring len = query_header_string(req, WINHTTP_QUERY_CONTENT_LENGTH); !len.empty())
            total = std::wcstoull(len.c_str(), nullptr, 10);

        fs::create_directories(destination.parent_path());
        fs::path part = destination;
        part += L".part";
        {
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            if (!out) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(part));

            std::vector<char> buf(1 << 16);
            uint64_t          received = 0;
            while (true) {
                DWORD read = 0;
                if (!WinHttpReadData(req, buf.data(), static_cast<DWORD>(buf.size()), &read)) throw_net("download interrupted");
                if (read == 0) break;
                out.write(buf.data(), read);
                if (!out) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(part));
                received += read;
                if (options.progress && !options.progress(received, total)) {
                    out.close();
                    std::error_code ec;
                    fs::remove(part, ec);
                    throw Error(ExitCode::Cancelled, "download cancelled");
                }
            }
            if (total != 0 && received != total)
                throw Error(ExitCode::NetworkError,
                            "incomplete download (" + std::to_string(received) + " of " + std::to_string(total) + " bytes)");
        }
        if (!MoveFileExW(part.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING))
            win::throw_error("cannot move downloaded file to " + path_to_utf8(destination));
    }

    Internet session_;
};

} // namespace

std::unique_ptr<HttpClient> make_http_client() { return std::make_unique<WinHttpClient>(); }

} // namespace cyi
