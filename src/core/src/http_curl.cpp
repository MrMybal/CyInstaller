// HTTP client on libcurl (Linux), same rules as the WinHTTP one: HTTPS only, TLS 1.2 or later,
// redirects followed by hand so that every hop is checked against the allowed hosts.
//
// libcurl is loaded when the first request is made (dlopen), not linked: distributions version its
// symbols differently (CURL_OPENSSL_4 on Debian and Ubuntu, none on Fedora or Arch), so a linked
// engine would only start on the family it was built on. The few constants used are those of the
// libcurl ABI, stable since libcurl 7 (checked against curl.h 8.5).

#include "cyi/http.hpp"

#include "cyi/error.hpp"
#include "cyi/text.hpp"
#include "cyi/version.hpp"
#include "sys.hpp"

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <mutex>

namespace cyi {

namespace {

// --- libcurl, loaded at run time ------------------------------------------------------------------

using CURL     = void;
using CURLcode = int;
struct curl_slist;

constexpr int  CURLE_OK                 = 0;
constexpr int  CURLOPT_WRITEDATA        = 10001;
constexpr int  CURLOPT_URL              = 10002;
constexpr int  CURLOPT_LOW_SPEED_LIMIT  = 19;
constexpr int  CURLOPT_LOW_SPEED_TIME   = 20;
constexpr int  CURLOPT_USERAGENT        = 10018;
constexpr int  CURLOPT_HTTPHEADER       = 10023;
constexpr int  CURLOPT_HEADERDATA       = 10029;
constexpr int  CURLOPT_SSLVERSION       = 32;
constexpr int  CURLOPT_FOLLOWLOCATION   = 52;
constexpr int  CURLOPT_CONNECTTIMEOUT   = 78;
constexpr int  CURLOPT_NOSIGNAL         = 99;
constexpr int  CURLOPT_PROTOCOLS        = 181;     // before libcurl 7.85
constexpr int  CURLOPT_PROTOCOLS_STR    = 10318;   // libcurl 7.85 and later
constexpr int  CURLOPT_WRITEFUNCTION    = 20011;
constexpr int  CURLOPT_HEADERFUNCTION   = 20079;
constexpr long CURLPROTO_HTTPS          = 2;
constexpr long CURL_SSLVERSION_TLSv1_2  = 6;
constexpr long CURL_GLOBAL_DEFAULT      = 3;

struct CurlApi {
    CURLcode (*global_init)(long)                          = nullptr;
    CURL* (*easy_init)()                                   = nullptr;
    CURLcode (*easy_setopt)(CURL*, int, ...)               = nullptr;
    CURLcode (*easy_perform)(CURL*)                        = nullptr;
    void (*easy_cleanup)(CURL*)                            = nullptr;
    const char* (*easy_strerror)(CURLcode)                 = nullptr;
    curl_slist* (*slist_append)(curl_slist*, const char*)  = nullptr;
    void (*slist_free_all)(curl_slist*)                    = nullptr;
};

template <class F>
bool bind(void* lib, const char* name, F& fn)
{
    fn = reinterpret_cast<F>(::dlsym(lib, name));
    return fn != nullptr;
}

// The libcurl of the system: OpenSSL build first, then the GnuTLS and NSS ones (Debian names).
const CurlApi& curl()
{
    static CurlApi    api;
    static bool       ok = false;
    static std::once_flag once;
    std::call_once(once, [] {
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl-nss.so.4", "libcurl.so"}) {
            void* lib = ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (!lib) continue;
            CurlApi a;
            if (bind(lib, "curl_global_init", a.global_init) && bind(lib, "curl_easy_init", a.easy_init) &&
                bind(lib, "curl_easy_setopt", a.easy_setopt) && bind(lib, "curl_easy_perform", a.easy_perform) &&
                bind(lib, "curl_easy_cleanup", a.easy_cleanup) && bind(lib, "curl_easy_strerror", a.easy_strerror) &&
                bind(lib, "curl_slist_append", a.slist_append) && bind(lib, "curl_slist_free_all", a.slist_free_all)) {
                a.global_init(CURL_GLOBAL_DEFAULT);
                api = a;
                ok  = true;
                return;   // the library stays loaded for the life of the process
            }
            ::dlclose(lib);
        }
    });
    if (!ok)
        throw Error(ExitCode::NetworkError,
                    "libcurl is not installed: install the curl package of the distribution (libcurl4, libcurl)");
    return api;
}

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
    bool                                       write_failed = false;   // the local file, not the network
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
    if (t.file && std::fwrite(data, 1, bytes, t.file) != bytes) {
        t.write_failed = true;
        return 0;
    }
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
    CurlHttpClient() = default;

    void download(const std::string& url, const fs::path& destination, const DownloadOptions& options) override
    {
        fs::create_directories(destination.parent_path());
        fs::path part = destination;   // one partial file per process: two downloads never write into each other
        part += "." + std::to_string(::getpid()) + ".part";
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
        const bool      flushed = std::fclose(f) == 0;
        std::error_code ec;
        if (!flushed) {
            fs::remove(part, ec);
            throw Error(ExitCode::Error, "cannot write the downloaded file (is the disk full?)");
        }
        if (t.status != 200) {
            fs::remove(part, ec);
            throw Error(ExitCode::NetworkError, "HTTP " + std::to_string(t.status) + " for " + url);
        }
        if (t.content_length != 0 && t.received != t.content_length) {
            fs::remove(part, ec);
            throw Error(ExitCode::NetworkError,
                        "incomplete download (" + std::to_string(t.received) + " of " + std::to_string(t.content_length) + " bytes)");
        }
        try {
            if (!sys::rename_path(part, destination, true))
                throw Error(ExitCode::Error, "cannot move downloaded file to " + path_to_utf8(destination));
        } catch (...) {
            fs::remove(part, ec);
            throw;
        }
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

            const CurlApi& c    = curl();
            CURL*          easy = c.easy_init();
            if (!easy) throw Error(ExitCode::NetworkError, "cannot reach " + host);
            curl_slist* list = nullptr;
            if (hop == 0)   // headers (If-None-Match, Accept) are for the first host only
                for (const auto& [k, v] : headers) list = c.slist_append(list, (k + ": " + v).c_str());
            const std::string agent = "CyInstaller/" + std::string(kEngineVersion);
            using HeaderFn = size_t (*)(char*, size_t, size_t, void*);
            c.easy_setopt(easy, CURLOPT_URL, url.c_str());
            if (c.easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "https") != CURLE_OK)   // older libcurl
                c.easy_setopt(easy, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
            c.easy_setopt(easy, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
            c.easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 0L);   // redirects are validated by hand
            c.easy_setopt(easy, CURLOPT_USERAGENT, agent.c_str());
            c.easy_setopt(easy, CURLOPT_HTTPHEADER, list);
            c.easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, 15L);
            c.easy_setopt(easy, CURLOPT_LOW_SPEED_LIMIT, 1L);
            c.easy_setopt(easy, CURLOPT_LOW_SPEED_TIME, 60L);
            c.easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
            c.easy_setopt(easy, CURLOPT_HEADERFUNCTION, static_cast<HeaderFn>(on_header));
            c.easy_setopt(easy, CURLOPT_HEADERDATA, static_cast<void*>(&t));
            c.easy_setopt(easy, CURLOPT_WRITEFUNCTION, static_cast<HeaderFn>(on_body));
            c.easy_setopt(easy, CURLOPT_WRITEDATA, static_cast<void*>(&t));
            const CURLcode rc = c.easy_perform(easy);
            c.slist_free_all(list);
            c.easy_cleanup(easy);

            if (t.cancelled) throw Error(ExitCode::Cancelled, "download cancelled");
            // A full disk is not "offline": callers fall back to their cache on a network error only.
            if (t.write_failed) throw Error(ExitCode::Error, "cannot write the downloaded file (is the disk full?)");
            if (rc != CURLE_OK && !t.too_large)
                throw Error(ExitCode::NetworkError, "request failed for " + url + ": " + c.easy_strerror(rc));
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
