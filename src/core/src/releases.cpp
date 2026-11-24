#include "cyi/releases.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/platform.hpp"
#include "cyi/text.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>

namespace cyi {

using json = nlohmann::json;

namespace {

void sort_newest_first(std::vector<ReleaseInfo>& list)
{
    std::sort(list.begin(), list.end(), [](const ReleaseInfo& a, const ReleaseInfo& b) { return a.version > b.version; });
}

class GitHubSource final : public ReleaseSource {
public:
    explicit GitHubSource(std::string repo) : repo_(std::move(repo)), http_(make_http_client()) {}

    std::string describe() const override { return "github.com/" + repo_; }

    void fetch(const std::string& tag, const std::string& asset, const fs::path& destination,
               const DownloadOptions& options) override
    {
        const std::string url = tag.empty() ? "https://github.com/" + repo_ + "/releases/latest/download/" + asset
                                            : "https://github.com/" + repo_ + "/releases/download/" + tag + "/" + asset;
        DownloadOptions opts = options;
        opts.allowed_hosts   = github_hosts();
        http_->download(url, destination, opts);
    }

    std::vector<ReleaseInfo> list(const fs::path& cache_dir) override
    {
        const fs::path cache = cache_dir / L"releases.json";
        json           cached;
        std::error_code ec;
        if (fs::exists(cache, ec)) {
            try {
                cached = read_json_file(cache);
            } catch (...) {
            }
        }
        std::vector<std::pair<std::string, std::string>> headers = {{"Accept", "application/vnd.github+json"},
                                                                    {"X-GitHub-Api-Version", "2022-11-28"}};
        if (cached.is_object() && cached.contains("etag")) headers.emplace_back("If-None-Match", cached["etag"].get<std::string>());

        DownloadOptions opts;
        opts.allowed_hosts = github_hosts();
        const auto resp = http_->get_text("https://api.github.com/repos/" + repo_ + "/releases?per_page=20", headers, opts);

        json body;
        if (resp.status == 304 && cached.contains("body")) {
            body = cached["body"];
        } else if (resp.status == 200) {
            try {
                body = json::parse(resp.body);
            } catch (const json::exception&) {
                throw Error(ExitCode::NetworkError, "invalid answer from the GitHub API");
            }
            write_json_atomic(cache, {{"etag", resp.etag}, {"body", body}});
        } else if (resp.status == 403 || resp.status == 429) {
            throw Error(ExitCode::NetworkError, "GitHub API rate limit reached, try again later");
        } else {
            throw Error(ExitCode::NetworkError, "GitHub API answered HTTP " + std::to_string(resp.status));
        }

        std::vector<ReleaseInfo> out;
        for (const auto& rel : body) {
            if (!rel.is_object() || rel.value("draft", false)) continue;
            const std::string tag = rel.value("tag_name", "");
            if (auto v = SemVer::parse(tag)) out.push_back({tag, *v, rel.value("prerelease", v->is_prerelease())});
        }
        sort_newest_first(out);
        return out;
    }

private:
    std::string                 repo_;
    std::unique_ptr<HttpClient> http_;
};

// <root>/<owner>/<repo>/<tag>/<asset>
class FolderSource final : public ReleaseSource {
public:
    FolderSource(fs::path root, const std::string& repo) : dir_(std::move(root) / path_from_utf8(repo)), repo_(repo) {}

    std::string describe() const override { return path_to_utf8(dir_); }

    void fetch(const std::string& tag, const std::string& asset, const fs::path& destination,
               const DownloadOptions& options) override
    {
        std::string t = tag;
        if (t.empty()) {
            for (const auto& r : list({}))
                if (!r.prerelease) {
                    t = r.tag;
                    break;
                }
            if (t.empty()) throw Error(ExitCode::NetworkError, "no release published for " + repo_);
        }
        const fs::path src = dir_ / widen(t) / widen(asset);
        std::error_code ec;
        if (!fs::is_regular_file(src, ec)) throw Error(ExitCode::NetworkError, "HTTP 404 for " + t + "/" + asset);
        fs::create_directories(destination.parent_path());
        fs::copy_file(src, destination, fs::copy_options::overwrite_existing);
        const auto size = fs::file_size(destination);
        if (options.progress) options.progress(size, size);
    }

    std::vector<ReleaseInfo> list(const fs::path&) override
    {
        std::vector<ReleaseInfo> out;
        std::error_code          ec;
        if (!fs::is_directory(dir_, ec)) throw Error(ExitCode::NetworkError, "cannot reach " + describe());
        for (const auto& e : fs::directory_iterator(dir_, ec)) {
            if (!e.is_directory()) continue;
            const std::string tag = narrow(e.path().filename().wstring());
            if (auto v = SemVer::parse(tag)) out.push_back({tag, *v, v->is_prerelease()});
        }
        sort_newest_first(out);
        return out;
    }

private:
    fs::path    dir_;
    std::string repo_;
};

} // namespace

std::unique_ptr<ReleaseSource> make_release_source(const std::string& github_repo)
{
    if (sandbox_root()) {
        wchar_t* value = nullptr;
        size_t   len   = 0;
        if (_wdupenv_s(&value, &len, L"CYI_RELEASES_DIR") == 0 && value) {
            const std::wstring dir(value);
            std::free(value);
            if (!dir.empty()) return std::make_unique<FolderSource>(fs::path(dir), github_repo);
        }
    }
    return std::make_unique<GitHubSource>(github_repo);
}

std::string channel_tag(ReleaseSource& source, const std::string& channel, const fs::path& cache_dir)
{
    if (channel != "beta") return {};
    const auto list = source.list(cache_dir);
    if (list.empty()) throw Error(ExitCode::NetworkError, "no release published on " + source.describe());
    return list.front().tag;
}

} // namespace cyi
