#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cyi {

inline constexpr std::string_view kEngineVersion = CYI_ENGINE_VERSION;
inline constexpr int              kProtocol      = CYI_PROTOCOL;

// Semantic Versioning 2.0 (build metadata is parsed and ignored for ordering).
struct SemVer {
    uint64_t                 major = 0;
    uint64_t                 minor = 0;
    uint64_t                 patch = 0;
    std::vector<std::string> prerelease;   // "beta.1" -> {"beta", "1"}
    std::string              build;

    static std::optional<SemVer> parse(std::string_view text);   // accepts a leading 'v'
    std::string                  to_string() const;
    bool                         is_prerelease() const noexcept { return !prerelease.empty(); }

    friend std::strong_ordering operator<=>(const SemVer& a, const SemVer& b);
    friend bool operator==(const SemVer& a, const SemVer& b) { return (a <=> b) == 0; }
};

} // namespace cyi
