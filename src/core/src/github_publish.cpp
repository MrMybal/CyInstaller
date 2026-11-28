#include "cyi/github_publish.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/platform.hpp"
#include "cyi/sha256.hpp"
#include "cyi/signing.hpp"
#include "cyi/text.hpp"
#include <algorithm>
#include <chrono>
#include <regex>
#include <set>
#include <thread>

namespace cyi {
namespace {
struct Result { int code; std::string text; };
class GitHub {
    fs::path executable_;
public:
    explicit GitHub(const fs::path& exe) : executable_(exe.empty() ? find_in_path(exe_name("gh")) : fs::absolute(exe)) {
        if (executable_.empty() || !fs::is_regular_file(executable_)) throw Error(ExitCode::InvalidArgs, "install GitHub CLI and authenticate with gh auth login before publishing");
    }
    Result command(const std::vector<std::string>& values) {
        std::wstring args;
        for (const auto& value : values) { if (!args.empty()) args += L" "; args += quote_argument(widen(value)); }
        RunOptions options; options.timeout = std::chrono::minutes(10);
        options.environment = {{L"GH_PROMPT_DISABLED", L"1"}, {L"GH_NO_UPDATE_NOTIFIER", L"1"}, {L"GH_DEBUG", L""}, {L"GH_FORCE_TTY", L""}};
        std::string text; options.on_output = [&](const std::string& line) { text += line + "\n"; };
        auto result = run_captured(executable_, args, options);
        return {result.timed_out ? -1 : result.exit_code, std::move(text)};
    }
    std::string require(const std::vector<std::string>& args) {
        auto result = command(args);
        if (result.code != 0) throw Error(ExitCode::NetworkError, "GitHub CLI operation failed; check authentication, repository access and workflow configuration");
        return result.text;
    }
};
struct Temporary {
    fs::path path = create_unique_directory(fs::temp_directory_path(), L"cyinstall-github-");
    ~Temporary() { std::vector<std::string> errors; remove_tree(path, errors); }
};
void validate_repo(const std::string& repo) {
    static const std::regex pattern("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$");
    if (!std::regex_match(repo, pattern)) throw Error(ExitCode::InvalidArgs, "provide an explicit owner/repository for publishing");
}
} // namespace

json publish_root_authorization(const fs::path& document, const Manifest& manifest, const fs::path& executable) {
    if (manifest.signing.mode != "root") throw Error(ExitCode::InvalidArgs, "root publishing requires the root verification mode");
    validate_repo(manifest.github);
    const auto doc = read_json_file(document);
    const auto body = verify_root_policy(doc, manifest.app.id, manifest.signing.root_key);
    GitHub gh(executable); Temporary work;
    const auto local = work.path / "cyinstaller-trust.json"; write_json_atomic(local, doc);
    auto view = gh.command({"release", "view", "cyinstaller-trust", "--repo", manifest.github, "--json", "isDraft,isPrerelease,assets"});
    if (view.code == 0) {
        const auto info = json::parse(view.text);
        if (info.value("isDraft", false) || !info.value("isPrerelease", false))
            throw Error(ExitCode::InvalidArgs, "cyinstaller-trust must be a published prerelease, never the latest application release");
        bool has_policy = false;
        for (const auto& asset : info.at("assets")) has_policy |= asset.value("name", "") == "cyinstaller-trust.json";
        if (has_policy) {
            gh.require({"release", "download", "cyinstaller-trust", "--repo", manifest.github, "--pattern", "cyinstaller-trust.json", "--dir", path_to_utf8(work.path / "remote")});
            const auto old_doc = read_json_file(work.path / "remote/cyinstaller-trust.json");
            const auto old = verify_root_policy(old_doc, manifest.app.id, manifest.signing.root_key, 0, false);
            if (old == body) return {{"code", 0}, {"status", "up_to_date"}, {"message", "the root authorization is already published"}};
            if (old.at("version").get<uint64_t>() >= body.at("version").get<uint64_t>())
                throw Error(ExitCode::IntegrityFailed, "the published root authorization has an equal or newer version");
        }
        gh.require({"release", "upload", "cyinstaller-trust", path_to_utf8(local), "--repo", manifest.github, "--clobber"});
    } else {
        gh.require({"release", "create", "cyinstaller-trust", path_to_utf8(local), "--repo", manifest.github, "--prerelease", "--latest=false",
                    "--title", "CyInstaller update trust", "--notes", "Public root-signed update authorizations."});
    }
    return {{"code", 0}, {"status", "ok"}, {"root_version", body.at("version")}, {"message", "public root authorization published"}};
}

json sign_release_on_github(const GitHubSigningRequest& req, OperationContext& ctx) {
    const auto dir = fs::absolute(req.directory);
    const auto update = inspect_prepared_release(dir);
    const auto loaded = load_manifest_file(dir / "cyinstaller.json"); const auto& manifest = *loaded.manifest;
    validate_repo(manifest.github);
    if (manifest.signing.mode == "github") throw Error(ExitCode::InvalidArgs, "GitHub-only mode has no remote signing step");
    static const std::regex workflow("^[A-Za-z0-9_.-]+\\.ya?ml$"), reference("^[A-Za-z0-9][A-Za-z0-9_./-]{0,127}$");
    if (!std::regex_match(req.workflow, workflow) || !std::regex_match(req.ref, reference) || req.ref.find("..") != std::string::npos)
        throw Error(ExitCode::InvalidArgs, "provide a workflow filename and a valid explicit workflow ref");
    ctx.cancel.throw_if_cancelled();
    GitHub gh(req.gh_executable); Temporary temporary;
    auto verification = req.verification_session;
    if (manifest.signing.mode == "root" && verification.root_policy.empty()) verification.root_policy = dir / "cyinstaller-trust.json";
    stage_security_resources(manifest.signing, req.verifier_dir, verification, temporary.path / "verifier");
    if (manifest.signing.mode == "root") {
        const auto policy = effective_root_policy(manifest.signing, manifest.app.id,
            {dir / "cyinstaller-trust.json", temporary.path / "verifier/cyinstaller-trust.json"});
        const auto& keys = policy.at("signed").at("keys");
        if (std::find(keys.begin(), keys.end(), manifest.signing.publisher_key) == keys.end())
            throw Error(ExitCode::IntegrityFailed, "the prepared signer is revoked by the current root authority");
    }
    const auto tag = "v" + update.version.to_string();
    std::set<std::string> names = {"update.json", "cyinstaller.json", "SHA256SUMS.txt"};
    for (const auto& [platform, kinds] : update.assets) for (const auto& [kind, asset] : kinds) names.insert(asset.file);
    if (manifest.signing.mode == "root") names.insert("cyinstaller-trust.json");
    if (fs::is_regular_file(dir / "CYINSTALLER-SIGNING-PENDING.json")) names.insert("CYINSTALLER-SIGNING-PENDING.json");
    for (const auto& name : names) if (!fs::is_regular_file(dir / path_from_utf8(name)))
        throw Error(ExitCode::InvalidArgs, "a prepared public release file is missing: " + name);
    auto view = gh.command({"release", "view", tag, "--repo", manifest.github, "--json", "isDraft,assets"});
    if (view.code == 0) {
        const auto info = json::parse(view.text);
        if (!info.value("isDraft", false)) throw Error(ExitCode::InvalidArgs, "refuse to replace assets of an already published release");
        for (const auto& asset : info.at("assets")) {
            const auto name = asset.value("name", "");
            if (!names.contains(name) && name != "update.json.sig")
                throw Error(ExitCode::InvalidArgs, "the draft contains other assets; assemble the complete multi-platform release locally first");
        }
    } else {
        gh.require({"release", "create", tag, "--repo", manifest.github, "--draft", "--target", req.ref,
                    "--title", manifest.app.name + " " + update.version.to_string(), "--notes", "Prepared application release; signing pending."});
    }
    ctx.events.step("github_upload", StepStatus::Start, "Uploading the prepared draft");
    // Only explicitly described assets are uploaded, never arbitrary files from the output directory.
    for (const auto& name : names) {
        ctx.cancel.throw_if_cancelled();
        gh.require({"release", "upload", tag, path_to_utf8(dir / path_from_utf8(name)), "--repo", manifest.github, "--clobber"});
    }
    ctx.events.step("github_upload", StepStatus::Done);
    const auto request_id = path_to_utf8(temporary.path.filename());
    ctx.events.step("github_sign", StepStatus::Start, "Starting the explicitly requested GitHub signing workflow");
    gh.require({"workflow", "run", req.workflow, "--repo", manifest.github, "--ref", req.ref,
                "-f", "release_tag=" + tag, "-f", "request_id=" + request_id});
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(20);
    bool complete = false; std::string run_url;
    while (std::chrono::steady_clock::now() < deadline) {
        ctx.cancel.throw_if_cancelled();
        const auto runs = json::parse(gh.require({"run", "list", "--repo", manifest.github, "--workflow", req.workflow, "--event", "workflow_dispatch",
            "--limit", "30", "--json", "databaseId,displayTitle,status,conclusion,url"}));
        for (const auto& run : runs) {
            if (run.value("displayTitle", "") != "CyInstaller signing " + request_id) continue;
            run_url = run.value("url", "");
            if (run.value("status", "") != "completed") continue;
            if (run.value("conclusion", "") != "success") throw Error(ExitCode::Error, "the GitHub signing workflow did not succeed; the release remains a draft");
            complete = true;
        }
        if (complete) break;
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
    if (!complete) throw Error(ExitCode::NetworkError, "timed out waiting for signing; check the workflow and resume from the draft");
    auto download = [&](const std::string& name) {
        gh.require({"release", "download", tag, "--repo", manifest.github, "--pattern", name, "--dir", path_to_utf8(temporary.path / "signed")});
    };
    download("update.json"); download("update.json.sig");
    if (manifest.signing.mode == "root") download("cyinstaller-trust.json");
    if (read_file_bytes(dir / "update.json") != read_file_bytes(temporary.path / "signed/update.json"))
        throw Error(ExitCode::IntegrityFailed, "GitHub returned different metadata; the release will not be published");
    std::vector<fs::path> roots;
    if (manifest.signing.mode == "root") roots.push_back(dir / "cyinstaller-trust.json");
    (void)verify_release_metadata(temporary.path / "signed/update.json", manifest.signing, manifest.app.id, temporary.path / "verifier", roots);
    fs::copy_file(temporary.path / "signed/update.json.sig", dir / "update.json.sig", fs::copy_options::overwrite_existing);
    std::error_code ec; fs::remove(dir / "CYINSTALLER-SIGNING-PENDING.json", ec);
    std::string sums;
    for (const auto& name : names) if (name != "SHA256SUMS.txt" && name != "CYINSTALLER-SIGNING-PENDING.json") sums += sha256_file(dir / path_from_utf8(name)) + "  " + name + "\n";
    sums += sha256_file(dir / "update.json.sig") + "  update.json.sig\n";
    write_text_atomic(dir / "SHA256SUMS.txt", sums);
    ctx.events.step("github_sign", StepStatus::Done);
    ctx.cancel.throw_if_cancelled();
    if (req.publish) {
        if (manifest.signing.mode == "root") publish_root_authorization(dir / "cyinstaller-trust.json", manifest, req.gh_executable);
        ctx.cancel.throw_if_cancelled();
        auto args = std::vector<std::string>{"release", "edit", tag, "--repo", manifest.github, "--draft=false"};
        if (update.version.is_prerelease()) args.push_back("--prerelease");
        gh.require(args);
    }
    return {{"code", 0}, {"status", "ok"}, {"draft", !req.publish}, {"tag", tag}, {"run_url", run_url},
            {"message", req.publish ? "release signed, verified and published" : "release signed and verified; draft retained"}};
}
} // namespace cyi
