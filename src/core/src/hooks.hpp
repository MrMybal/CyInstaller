#pragma once

// Hooks (docs/03-manifest.md §12) and legacy cleanup (internal).

#include "cyi/context.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/manifest.hpp"
#include "cyi/state.hpp"
#include "cyi/variables.hpp"

#include <string>
#include <vector>

namespace cyi::detail {

struct HookContext {
    std::string              operation;   // install | update | repair | modify | uninstall
    std::string              app_id;
    std::string              version;
    std::string              previous_version;
    Scope                    scope = Scope::User;
    fs::path                 install_dir;
    ResolvedPaths            paths;
    nlohmann::json           options = nlohmann::json::object();
    std::vector<std::string> components;
    std::string              ui = "silent";   // gui | console | silent
    bool                     clean = false;
};

// Runs the hook `name` if the manifest defines one. Failures follow the hook's "on_failure":
// rollback -> throws Error(HookFailed); warn -> warning; ignore -> debug log.
void run_hook(std::string_view name, const Manifest& manifest, const Variables& vars, const HookContext& hc,
              const fs::path& working_dir, EventSink& events);

// Runs an arbitrary hook definition (used by legacy "hook" actions).
void run_hook_def(std::string_view label, const HookDef& hook, const Variables& vars, const HookContext& hc,
                  const fs::path& working_dir, EventSink& events);

bool legacy_detected(const Manifest& manifest, const Variables& vars);

// Runs every legacy action (install). Asks for confirmation in interactive mode.
void run_legacy(const Manifest& manifest, const Variables& vars, const HookContext& hc, OperationContext& ctx,
                EventSink& events);

// Deletes what the delete_* legacy actions designate (clean uninstall), with the safety rules.
void clean_legacy_leftovers(const Manifest& manifest, const Variables& vars, const ProtectedFolders& pf,
                            const AppIdentity& app, EventSink& events);

} // namespace cyi::detail
