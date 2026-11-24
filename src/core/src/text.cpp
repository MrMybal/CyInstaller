#include "cyi/text.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <ctime>
#include <stdexcept>

namespace cyi {

std::wstring widen(std::string_view utf8)
{
    if (utf8.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                        static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) throw std::runtime_error("invalid UTF-8 text");
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()),
                        out.data(), len);
    return out;
}

std::string narrow(std::wstring_view wide)
{
    if (wide.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (len <= 0) throw std::runtime_error("invalid UTF-16 text");
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len,
                        nullptr, nullptr);
    return out;
}

std::string path_to_utf8(const fs::path& p)
{
    std::wstring w = p.wstring();
    std::replace(w.begin(), w.end(), L'\\', L'/');
    return narrow(w);
}

fs::path path_from_utf8(std::string_view utf8)
{
    return fs::path(widen(utf8)).make_preferred();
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
    return a.size() == b.size() &&
           CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
                                static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

fs::path normalize_path(const fs::path& p)
{
    fs::path n = p.lexically_normal();
    std::wstring s = n.wstring();
    // Keep "C:\" but strip trailing separators elsewhere.
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return fs::path(s);
}

bool path_equals(const fs::path& a, const fs::path& b)
{
    return iequals(normalize_path(a).wstring(), normalize_path(b).wstring());
}

bool path_is_within(const fs::path& child, const fs::path& parent)
{
    const fs::path c = normalize_path(child);
    const fs::path p = normalize_path(parent);
    auto ci = c.begin();
    for (auto pi = p.begin(); pi != p.end(); ++pi, ++ci) {
        if (pi->empty()) continue;           // trailing empty element
        if (ci == c.end()) return false;
        if (!iequals(pi->wstring(), ci->wstring())) return false;
    }
    return true;
}

std::string utc_now_iso8601()
{
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    gmtime_s(&tm, &now);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

std::string ui_language()
{
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
        std::string lang = narrow(name);
        const auto dash = lang.find('-');
        return to_lower_ascii(lang.substr(0, dash));
    }
    return "en";
}

} // namespace cyi
