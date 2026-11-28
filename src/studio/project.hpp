#pragma once

#include <cyi/manifest.hpp>
#include <cyi/release.hpp>
#include <cyi/github_publish.hpp>
#include <string>
#include <vector>

namespace cyi::studio {

struct Issue {
    std::string field;
    std::string en;
    std::string fr;
    bool warning = false;
};

// Studio metadata contains paths/settings only. The signing secret is session-owned.
struct Project {
    fs::path manifest_file;
    fs::path project_file;
    json manifest;
    fs::path app_dir;
    fs::path portable_app_dir;
    fs::path output_dir;
    fs::path changelog_file;
    fs::path previous_update;
    std::string changelog;
    std::string version = "1.0.0";
    std::string platform;
    bool websetup = false;
    std::string signing_provider = "local"; // local | github_actions; never selects the verification policy
    fs::path root_policy; // public root authorization, safe to save relative to the project
    fs::path sigstore_root; // authenticated public trust material, not a private key
    SigningSession signing_session; // credentials, key references and tool paths stay in memory
    fs::path github_cli; // authoring tool, session only
    std::string signing_workflow = "sign-release.yml", signing_ref = "main";
    bool publish_after_signing = false;

    static Project create(const fs::path& root);
    static Project open(const fs::path& file);
    void save() const;
    fs::path root() const;
    fs::path release_dir() const;
    std::vector<Issue> validate(const fs::path& engine_dir, const fs::path& secret_file, bool for_build) const;
    ReleaseRequest release_request(const fs::path& engine_dir, const fs::path& secret_file) const;
    GitHubSigningRequest github_signing_request(const fs::path& engine_dir) const;
    std::string import_asset(const fs::path& source) const;
    std::string import_apt_key(const fs::path& source) const;
};

// Refuses existing files and any destination inside a project/payload/output tree.
std::string create_signing_key(Project& project, const fs::path& folder, bool root_authority = false);
std::string read_secret(const fs::path& file);

} // namespace cyi::studio
