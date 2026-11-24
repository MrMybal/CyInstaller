#pragma once

#include "cyi/http.hpp"
#include "cyi/version.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

struct ReleaseInfo {
    std::string tag;          // "v1.4.0"
    SemVer      version;
    bool        prerelease = false;
};

// Where the releases of an application come from (docs/02-repository-convention.md §4 and §6).
class ReleaseSource {
public:
    virtual ~ReleaseSource() = default;
    virtual std::string describe() const = 0;

    // Downloads `asset` of release `tag` ("" = latest stable release) to `destination`.
    // Throws Error(NetworkError) if the release or the asset does not exist.
    virtual void fetch(const std::string& tag, const std::string& asset, const fs::path& destination,
                       const DownloadOptions& options) = 0;

    // Published releases (drafts excluded), highest version first. `cache_dir` keeps the ETag
    // of the GitHub API answer: an unchanged list does not count in the rate limit.
    virtual std::vector<ReleaseInfo> list(const fs::path& cache_dir) = 0;
};

// GitHub releases of "owner/repo".
//
// Test mode: when CYI_SANDBOX is set and CYI_RELEASES_DIR points to a folder, releases are read
// from <CYI_RELEASES_DIR>/<owner>/<repo>/<tag>/<asset> instead (no network). The variable is
// ignored outside the sandbox.
std::unique_ptr<ReleaseSource> make_release_source(const std::string& github_repo);

// Tag of the newest release for a channel: "" (latest stable) for "stable", the highest version
// (pre-releases included) for "beta".
std::string channel_tag(ReleaseSource& source, const std::string& channel, const fs::path& cache_dir);

} // namespace cyi
