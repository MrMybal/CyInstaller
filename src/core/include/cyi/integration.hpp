#pragma once

#include "cyi/events.hpp"
#include "cyi/manifest.hpp"
#include "cyi/variables.hpp"

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {

class Transaction;

// System integrations declared in the manifest (docs/03-manifest.md §10): shortcuts, file
// associations, URL protocols, PATH, registry values. Each integration actually created is
// described by a JSON record stored in the receipt:
//
//   { "type": "shortcut", "path": "..." }
//   { "type": "registry_key", "hive": "HKCU", "key": "..." }              (deleted with its content)
//   { "type": "registry_value", "hive": "HKCU", "key": "...", "name": "..." }
//   { "type": "file_assoc_default", "hive": "HKCU", "key": ".ext", "prog_id": "..." }
//   { "type": "path_env", "hive": "HKCU", "key": "Environment", "dir": "..." }
//
// The "Apps & features" entry is handled by the operations, not here.

struct IntegrationContext {
    const Manifest&       manifest;
    const Variables&      vars;
    const nlohmann::json& options;
    Scope                 scope;
    std::string           lang;
    // The records of the installation before this operation (update, repair, modify): a registry key
    // it created stays its own when it is written again, instead of being recorded value by value
    // because it exists by now.
    const std::vector<nlohmann::json>* previous = nullptr;
};

// Creates the integrations whose conditions are true. Records go to `records`; their removal is
// recorded in `tx`.
void apply_integrations(const IntegrationContext& ctx, std::vector<nlohmann::json>& records, Transaction& tx,
                        EventSink& events);

// Removes one integration record. Missing items are not an error.
void remove_integration(const nlohmann::json& record, EventSink& events);

// Same, but what is removed is saved in `tx` first so that a rollback puts it back.
// `backup_root` receives removed shortcut files.
void remove_integration_undoable(const nlohmann::json& record, Transaction& tx, const fs::path& backup_root,
                                 EventSink& events);

// True if the integration described by the record is still in place.
bool integration_present(const nlohmann::json& record);

// Human-readable description of a record ("shortcut C:/...lnk").
std::string describe_integration(const nlohmann::json& record);

} // namespace cyi
