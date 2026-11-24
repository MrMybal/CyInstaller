#include "cyi/text.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <cwctype>
#include <stdexcept>

namespace cyi {

// UTF-8 <-> wchar_t: UTF-16 on Windows, UTF-32 elsewhere.
std::wstring widen(std::string_view utf8)
{
    std::wstring out;
    out.reserve(utf8.size());
    for (size_t i = 0; i < utf8.size();) {
        const auto c   = static_cast<unsigned char>(utf8[i]);
        uint32_t   cp  = 0;
        size_t     len = 0;
        if (c < 0x80) cp = c, len = 1;
        else if ((c & 0xE0) == 0xC0) cp = c & 0x1F, len = 2;
        else if ((c & 0xF0) == 0xE0) cp = c & 0x0F, len = 3;
        else if ((c & 0xF8) == 0xF0) cp = c & 0x07, len = 4;
        else throw std::runtime_error("invalid UTF-8 text");
        if (i + len > utf8.size()) throw std::runtime_error("invalid UTF-8 text");
        for (size_t k = 1; k < len; ++k) {
            const auto cc = static_cast<unsigned char>(utf8[i + k]);
            if ((cc & 0xC0) != 0x80) throw std::runtime_error("invalid UTF-8 text");
            cp = (cp << 6) | (cc & 0x3F);
        }
        // Overlong forms, surrogates and values beyond Unicode are refused.
        static constexpr uint32_t min_for_len[5] = {0, 0, 0x80, 0x800, 0x10000};
        if (cp < min_for_len[len] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) throw std::runtime_error("invalid UTF-8 text");
        i += len;
        if constexpr (sizeof(wchar_t) == 2) {
            if (cp >= 0x10000) {
                cp -= 0x10000;
                out += static_cast<wchar_t>(0xD800 + (cp >> 10));
                out += static_cast<wchar_t>(0xDC00 + (cp & 0x3FF));
                continue;
            }
        }
        out += static_cast<wchar_t>(cp);
    }
    return out;
}

std::string narrow(std::wstring_view wide)
{
    std::string out;
    out.reserve(wide.size());
    for (size_t i = 0; i < wide.size(); ++i) {
        uint32_t cp = static_cast<uint32_t>(wide[i]);
        if constexpr (sizeof(wchar_t) == 2) {
            if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < wide.size()) {
                const uint32_t lo = static_cast<uint32_t>(wide[i + 1]);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    ++i;
                }
            }
        }
        if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) cp = 0xFFFD;   // lone surrogate: replacement character
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

// Paths in UTF-8 with forward slashes (JSON, logs). On Linux a backslash is an ordinary character.
std::string path_to_utf8(const fs::path& p)
{
#ifdef _WIN32
    std::wstring w = p.wstring();
    std::replace(w.begin(), w.end(), L'\\', L'/');
    return narrow(w);
#else
    return p.string();   // the native encoding is UTF-8
#endif
}

fs::path path_from_utf8(std::string_view utf8)
{
#ifdef _WIN32
    return fs::path(widen(utf8)).make_preferred();
#else
    return fs::path(std::string(utf8));
#endif
}

std::string to_lower_ascii(std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool iequals(std::string_view a, std::string_view b) noexcept
{
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
               return std::tolower(x) == std::tolower(y);
           });
}

bool iequals(std::wstring_view a, std::wstring_view b) noexcept
{
#ifdef _WIN32
    return a.size() == b.size() &&
           CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
                                static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
#else
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) {
               return std::towupper(static_cast<wint_t>(x)) == std::towupper(static_cast<wint_t>(y));
           });
#endif
}

namespace {

// File names: case-insensitive on Windows, case-sensitive elsewhere.
bool same_name(const fs::path& a, const fs::path& b)
{
#ifdef _WIN32
    return iequals(a.wstring(), b.wstring());
#else
    return a.native() == b.native();
#endif
}

} // namespace

fs::path normalize_path(const fs::path& p)
{
    fs::path n = p.lexically_normal();
#ifdef _WIN32
    std::wstring s = n.wstring();
    // Keep "C:\" but strip trailing separators elsewhere.
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
#else
    std::string s = n.native();
    while (s.size() > 1 && s.back() == '/') s.pop_back();   // keep "/"
#endif
    return fs::path(s);
}

bool path_equals(const fs::path& a, const fs::path& b) { return same_name(normalize_path(a), normalize_path(b)); }

bool path_is_within(const fs::path& child, const fs::path& parent)
{
    const fs::path c = normalize_path(child);
    const fs::path p = normalize_path(parent);
    auto ci = c.begin();
    for (auto pi = p.begin(); pi != p.end(); ++pi, ++ci) {
        if (pi->empty()) continue;           // trailing empty element
        if (ci == c.end()) return false;
        if (!same_name(*pi, *ci)) return false;
    }
    return true;
}

std::string utc_now_iso8601()
{
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

std::string ui_language()
{
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
        std::string lang = narrow(name);
        const auto dash = lang.find('-');
        return to_lower_ascii(lang.substr(0, dash));
    }
#else
    // LC_ALL > LC_MESSAGES > LANG, e.g. "fr_FR.UTF-8" -> "fr".
    for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* v = std::getenv(var);
        if (!v || !*v) continue;
        std::string lang = v;
        lang             = lang.substr(0, lang.find_first_of("_.@"));
        if (lang == "C" || lang == "POSIX") break;
        if (!lang.empty()) return to_lower_ascii(lang);
    }
#endif
    return "en";
}

} // namespace cyi
