// `cyinstall prereq check|install` and the elevated plan runner (docs/06-prerequisites.md §3-4).

#include "cyi/operations.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/options.hpp"
#include "cyi/prereq.hpp"
#include "cyi/state.hpp"
#include "op_common.hpp"

namespace cyi {

using json = nlohmann::json;

json run_prereq(const PrereqRequest& req, OperationContext& ctx)
{
    std::optional<Receipt>  receipt;
    std::optional<Manifest> manifest;
    json                    options;
    std::string             arch = system_arch();

    if (!req.app_id.empty()) {
        detail::Opened o = detail::open_installation(req.app_id, req.scope, ctx.events);
        receipt          = std::move(o.receipt);
        manifest         = std::move(o.manifest);
        options          = receipt->options;
        arch             = receipt->arch;
    } else {
        auto loaded = load_manifest_file(req.manifest_file);
        if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
        manifest            = std::move(loaded.manifest);
        const Scope     sc  = req.scope.value_or(manifest->install.default_scope);
        const Variables v   = detail::base_variables(*manifest, sc, "0.0.0", arch);
        options             = detail::validated_options(*manifest, default_option_values(*manifest, v), req.options);
        const PlatformSection* section = manifest->section(os_name());
        if (arch == "arm64" && section && std::find(section->archs.begin(), section->archs.end(), arch) == section->archs.end())
            arch = "x64";
    }
    EventSink& ev = ctx.events;
    ev.start(req.install ? "prereq_install" : "prereq_check", manifest->app.id);

    if (req.download_only) {
        json files = json::array();
        for (const auto& i : evaluate_prerequisites(*manifest, options, arch)) {
            if (i.satisfied() && !req.include_optional) continue;
            if (!i.requirement.required && !req.include_optional) continue;
            if (i.definition.source.type == "system_package") continue;   // installed by the package manager
            const fs::path f = download_prerequisite(i, ctx, ev);
            files.push_back({{"id", i.requirement.id}, {"file", path_to_utf8(f)}, {"size", fs::file_size(f)}});
            ev.log(LogLevel::Info, "verified " + i.name + ": " + path_to_utf8(f));
        }
        return {{"code", 0}, {"status", "ok"}, {"app_id", manifest->app.id}, {"files", files},
                {"message", std::to_string(files.size()) + " installer(s) downloaded and verified"}};
    }

    if (!req.install) {
        const auto items  = evaluate_prerequisites(*manifest, options, arch);
        json       list   = json::array();
        std::string missing;
        for (const auto& i : items) {
            list.push_back(i.to_json(ctx.lang));
            if (!i.satisfied() && i.requirement.required) missing += (missing.empty() ? "" : ", ") + i.name;
        }
        const bool ok = missing.empty();
        return {{"code", ok ? 0 : static_cast<int>(ExitCode::PrereqMissing)},
                {"status", ok ? "ok" : "missing"},
                {"app_id", manifest->app.id},
                {"prerequisites", list},
                {"message", ok ? std::string("all required prerequisites are present") : "missing: " + missing}};
    }

    const PrereqOutcome out = ensure_prerequisites(*manifest, options, arch, {true, req.include_optional}, ctx, ev);
    if (receipt) {
        std::optional<OperationLock> lock;
        lock.emplace(receipt->scope, receipt->app_id, "prereq");
        receipt->prerequisites = out.records;
        save_receipt(*receipt);
    }
    json result = {{"code", out.reboot_required ? static_cast<int>(ExitCode::SuccessRebootRequired) : 0},
                   {"status", "ok"},
                   {"app_id", manifest->app.id},
                   {"prerequisites", out.records},
                   {"reboot_required", out.reboot_required},
                   {"message", out.reboot_required ? "prerequisites installed: restart the computer to finish"
                                                   : "prerequisites are installed"}};
    return result;
}

json run_prereq_elevated(const fs::path& plan_file, const fs::path& result_file, OperationContext& ctx)
{
    const json plan   = read_json_file(plan_file);
    const json result = run_prereq_plan(plan, ctx.events);
    write_json_atomic(result_file, result);
    return {{"code", 0}, {"status", "ok"}, {"results", result.at("results")}};
}

} // namespace cyi
