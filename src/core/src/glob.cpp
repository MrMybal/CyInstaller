#include "cyi/glob.hpp"

#include <cctype>

namespace cyi {
namespace {

bool same_char(char a, char b) noexcept
{
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
}

bool match(std::string_view p, std::string_view s) noexcept
{
    while (!p.empty()) {
        if (p.substr(0, 2) == "**") {
            std::string_view rest = p.substr(2);
            // "**/" may also match nothing at all (zero folders).
            if (!rest.empty() && rest.front() == '/' && match(rest.substr(1), s)) return true;
            for (size_t i = 0; i <= s.size(); ++i)
                if (match(rest, s.substr(i))) return true;
            return false;
        }
        if (p.front() == '*') {
            std::string_view rest = p.substr(1);
            for (size_t i = 0; i <= s.size(); ++i) {
                if (match(rest, s.substr(i))) return true;
                if (i < s.size() && s[i] == '/') break;
            }
            return false;
        }
        if (s.empty()) return false;
        if (p.front() == '?') {
            if (s.front() == '/') return false;
        } else if (!same_char(p.front(), s.front())) {
            return false;
        }
        p.remove_prefix(1);
        s.remove_prefix(1);
    }
    return s.empty();
}

} // namespace

bool glob_match(std::string_view pattern, std::string_view path) noexcept { return match(pattern, path); }

bool glob_match_any(const std::vector<std::string>& patterns, std::string_view path) noexcept
{
    for (const auto& p : patterns)
        if (match(p, path)) return true;
    return false;
}

size_t glob_specificity(std::string_view pattern) noexcept
{
    size_t n = 0;
    for (char c : pattern)
        if (c != '*' && c != '?') ++n;
    return n;
}

} // namespace cyi
