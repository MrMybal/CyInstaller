// HTTP client on libcurl (Linux), same rules as the WinHTTP one: HTTPS only, TLS 1.2 or later,
// redirects followed by hand so that every hop is checked against the allowed hosts.

#include "cyi/http.hpp"

#include "cyi/error.hpp"
#include "cyi/text.hpp"
#include "cyi/version.hpp"
#include "sys.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <cstdio>
#include <mutex>

namespace cyi {

namespace {

struct Transfer {
    long        status = 0;
    std::string location, etag;
    uint64_t    content_length = 0;
    uint64_t    received       = 0;
    // Where the body of a final answer goes.
    std::FILE*                                 file = nullptr;
    std::string*                               text = nullptr;
    const std::function<bool(uint64_t, uint64_t)>* progress = nullptr;
    bool                                       cancelled = false;
    bool                                       too_large = false;
};

bool is_redirect(long s) { return s == 301 || s == 302 || s == 303 || s == 307 || s == 308; }

size_t on_header(char* data, size_t size, size_t n, void* user)
{
    auto&       t    = *static_cast<Transfer*>(user);
    std::string line(data, size * n);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    if (line.rfind("HTTP/", 0) == 0) {   // a new answer (status line)
        t.status = 0;
        t.location.clear();
        t.etag.clear();
        t.content_length = 0;
        const size_t sp  = line.find(' ');
        if (sp != std::string::npos) t.status = std::strtol(line.c_str() + sp + 1, nullptr, 10);
        return size * n;
    }
    const size_t colon = line.find(':');
    if (colon == std::string::npos) return size * n;
    const std::string name  = to_lower_ascii(line.substr(0, colon));
    std::string       value = line.substr(colon + 1);
    value.erase(0, value.find_first_not_of(" \t"));
    if (name == "location") t.location = value;
    else if (name == "etag") t.etag = value;
    else if (name == "content-length") t.content_length = std::strtoull(value.c_str(), nullptr, 10);
    return size * n;
}

size_t on_body(char* data, size_t size, size_t n, void* user)
{
    auto&        t     = *static_cast<Transfer*>(user);
    const size_t bytes = size * n;
    if (is_redirect(t.status) || t.status != 200) {
        if (t.text && t.status != 200 && !is_redirect(t.status) && t.text->size() < (1u << 20)) t.text->append(data, bytes);
        return bytes;   // the body of a redirect or an error is not kept (except small error bodies for get_text)
    }
    if (t.file && std::fwrite(data, 1, bytes, t.file) != bytes) return 0;
    if (t.text) {
        t.text->append(data, bytes);
        if (t.text->size() > (64u << 20)) {
            t.too_large = true;
            return 0;
        }
    }
    t.received += bytes;
    if (t.progress && *t.progress && !(*t.progress)(t.received, t.content_length)) {
        t.cancelled = true;
        return 0;
    }
    return bytes;
}

class CurlHttpClient final : public HttpClient {
public:
    CurlHttpClient()
    {
        static std::once_flag once;
        std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    }

    void download(const std::string& url, const fs::path& destination, const DownloadOptions& options) override
    {
        fs::create_directories(destination.parent_path());
        fs::path part = destination;
        part += ".part";
        std::FILE* f = sys::open_file(part, "wb");
        if (!f) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(part));
        Transfer t;
        t.file     = f;
        t.progress = &options.progress;
        try {
            perform(url, {}, options, t);
        } catch (...) {
            std::fclose(f);
            std::error_code ec;
            fs::remove(part, ec);
            throw;
        }
        std::fclose(f);
        std::error_code ec;
        if (t.status != 200) {
            fs::remove(part, ec);
            throw Error(ExitCode::NetworkError, "HTTP " + std::to_string(t.status) + " for " + url);
        }
        if (t.content_length != 0 && t.received != t.content_length) {
            fs::remove(part, ec);
            throw Error(ExitCode::NetworkError,
                        "incomplete download (" + std::to_string(t.received) + " of " + std::to_string(t.content_length) + " bytes)");
        }
        if (!sys::rename_path(part, destination, true))
            throw Error(ExitCode::Error, "cannot move downloaded file to " + path_to_utf8(destination));
    }

    HttpTextResponse get_text(const std::string& url, const std::vector<std::pair<std::string, std::string>>& headers,
                              const DownloadOptions& options) override
    {
        HttpTextResponse out;
        Transfer         t;
        t.text = &out.body;
        perform(url, headers, options, t);
        if (t.too_large) throw Error(ExitCode::NetworkError, "response too large: " + url);
        out.status = static_cast<int>(t.status);
        out.etag   = t.etag;
        if (t.status == 304) out.body.clear();
        return out;
    }

private:
    static void perform(const std::string& start_url, const std::vector<std::pair<std::string, std::string>>& headers,
                        const DownloadOptions& options, Transfer& t)
    {
        std::string url = start_url;
        for (int hop = 0; hop <= options.max_redirects; ++hop) {
            std::string host, path;
            int         port = 0;
            if (!parse_https_url(url, host, path, port)) throw Error(ExitCode::NetworkError, "refusing non-HTTPS URL: " + url);
            if (!options.allowed_hosts.empty() &&
                std::none_of(options.allowed_hosts.begin(), options.allowed_hosts.end(), [&](const std::string& h) { return iequals(h, host); }))
                throw Error(ExitCode::NetworkError, "refusing download from untrusted host: " + host);

            CURL* curl = curl_easy_init();
            if (!curl) throw Error(ExitCode::NetworkError, "cannot reach " + host);
            curl_slist* list = nullptr;
            if (hop == 0)   // headers (If-None-Match, Accept) are for the first host only
                for (const auto& [k, v] : headers) list = curl_slist_append(list, (k + ": " + v).c_str());
            const std::string agent = "CyInstaller/" + std::string(kEngineVersion);
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
            curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);   // redirects are validated by hand
            curl_easy_setopt(curl, CURLOPT_USERAGENT, agent.c_str());
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, on_header);
            curl_easy_setopt(curl, CURLOPT_HEADERDATA, &t);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &t);
            const CURLcode rc = curl_easy_perform(curl);
            curl_slist_free_all(list);
            curl_easy_cleanup(curl);

            if (t.cancelled) throw Error(ExitCode::Cancelled, "download cancelled");
            if (rc != CURLE_OK && !t.too_large)
                throw Error(ExitCode::NetworkError, "request failed for " + url + ": " + curl_easy_strerror(rc));
            if (is_redirect(t.status)) {
                std::string location = t.location;
                if (location.empty()) throw Error(ExitCode::NetworkError, "redirect without location from " + url);
                if (location.front() == '/') location = "https://" + host + location;
                url = location;
                continue;
            }
            return;
        }
        throw Error(ExitCode::NetworkError, "too many redirects for " + start_url);
    }
};

} // namespace

std::unique_ptr<HttpClient> make_http_client() { return std::make_unique<CurlHttpClient>(); }

} // namespace cyi
