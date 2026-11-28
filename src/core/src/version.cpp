#include "cyi/version.hpp"

#include <charconv>

namespace cyi {
namespace {

bool parse_number(std::string_view s, uint64_t& out)
{
    if (s.empty() || (s.size() > 1 && s[0] == '0')) return false;   // no leading zeros
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

bool is_numeric(std::string_view s)
{
    if (s.empty()) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

bool valid_identifier(std::string_view s)
{
    if (s.empty()) return false;
    for (char c : s) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-';
        if (!ok) return false;
    }
    return !(is_numeric(s) && s.size() > 1 && s[0] == '0');
}

std::vector<std::string_view> split(std::string_view s, char sep)
{
    std::vector<std::string_view> parts;
    size_t start = 0;
    while (true) {
        const size_t pos = s.find(sep, start);
        parts.push_back(s.substr(start, pos - start));
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return parts;
}

} // namespace

std::optional<SemVer> SemVer::parse(std::string_view text)
{
    if (!text.empty() && (text[0] == 'v' || text[0] == 'V')) text.remove_prefix(1);

    SemVer v;
    if (const auto plus = text.find('+'); plus != std::string_view::npos) {
        v.build = std::string(text.substr(plus + 1));
        if (v.build.empty()) return std::nullopt;
        // SemVer build metadata: letters, digits, dots and hyphens only. A version ends up in file
        // names and command lines: no separator, quote or space gets in through it.
        for (const char c : v.build)
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '-')) return std::nullopt;
        text = text.substr(0, plus);
    }
    std::string_view core = text;
    if (const auto dash = text.find('-'); dash != std::string_view::npos) {
        core = text.substr(0, dash);
        for (auto id : split(text.substr(dash + 1), '.')) {
            if (!valid_identifier(id)) return std::nullopt;
            v.prerelease.emplace_back(id);
        }
    }
    const auto nums = split(core, '.');
    if (nums.size() != 3) return std::nullopt;
    if (!parse_number(nums[0], v.major) || !parse_number(nums[1], v.minor) || !parse_number(nums[2], v.patch))
        return std::nullopt;
    return v;
}

std::string SemVer::to_string() const
{
    std::string s = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    for (size_t i = 0; i < prerelease.size(); ++i) s += (i == 0 ? "-" : ".") + prerelease[i];
    if (!build.empty()) s += "+" + build;
    return s;
}

std::strong_ordering operator<=>(const SemVer& a, const SemVer& b)
{
    if (auto c = a.major <=> b.major; c != 0) return c;
    if (auto c = a.minor <=> b.minor; c != 0) return c;
    if (auto c = a.patch <=> b.patch; c != 0) return c;

    // A version without prerelease has higher precedence.
    if (a.prerelease.empty() && b.prerelease.empty()) return std::strong_ordering::equal;
    if (a.prerelease.empty()) return std::strong_ordering::greater;
    if (b.prerelease.empty()) return std::strong_ordering::less;

    const size_t n = std::min(a.prerelease.size(), b.prerelease.size());
    for (size_t i = 0; i < n; ++i) {
        const auto& x = a.prerelease[i];
        const auto& y = b.prerelease[i];
        const bool xn = is_numeric(x), yn = is_numeric(y);
        if (xn && yn) {
            uint64_t xv = 0, yv = 0;
            std::from_chars(x.data(), x.data() + x.size(), xv);
            std::from_chars(y.data(), y.data() + y.size(), yv);
            if (auto c = xv <=> yv; c != 0) return c;
        } else if (xn != yn) {
            return xn ? std::strong_ordering::less : std::strong_ordering::greater;   // numeric < alpha
        } else if (auto c = x.compare(y); c != 0) {
            return c < 0 ? std::strong_ordering::less : std::strong_ordering::greater;
        }
    }
    return a.prerelease.size() <=> b.prerelease.size();
}

} // namespace cyi
