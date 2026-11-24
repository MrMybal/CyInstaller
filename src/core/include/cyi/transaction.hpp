#pragma once

#include "cyi/events.hpp"
#include "cyi/manifest.hpp"

#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {

namespace fs = std::filesystem;

// Undo journal of an operation (docs/05-installer.md §3).
//
// Every change made to the system records its inverse. The journal is saved to
// {cyi_state}/apps/<id>/transaction.json after each record, so that a crash or a power loss
// can be undone by the next operation on the same application (Transaction::recover).
class Transaction {
public:
    Transaction(Scope scope, std::string app_id, std::string operation);
    ~Transaction();   // an active transaction is rolled back silently
    Transaction(const Transaction&)            = delete;
    Transaction& operator=(const Transaction&) = delete;

    // --- Undo records (executed in reverse order on rollback) ---
    void undo_remove_tree(const fs::path& path);          // something we created
    void undo_delete_file(const fs::path& path);
    void undo_remove_dir_if_empty(const fs::path& path);
    void undo_remove_integration(const nlohmann::json& integration);
    // On rollback, moves `from` back to `to` (records a move done by the caller from `to` to `from`).
    void undo_move(const fs::path& from, const fs::path& to);
    // Restores a registry key / value to the snapshot taken before changing it.
    void undo_restore_registry_key(const std::string& hive, const std::string& key, const nlohmann::json& snapshot);
    void undo_restore_registry_value(const std::string& hive, const std::string& key, const std::string& name,
                                     const nlohmann::json& snapshot /* null = value did not exist */);

    // Moves an existing file or folder out of the way (into `backup_root`, same volume) and records
    // its restoration. Does nothing if `target` does not exist.
    void backup_and_remove(const fs::path& target, const fs::path& backup_root);

    // Ends the transaction successfully: the journal and the backups are deleted.
    void commit();
    // Undoes every recorded change. Returns false if at least one undo step failed.
    bool rollback(EventSink& events);

    bool active() const noexcept { return active_; }

    // Rolls back the journal left by an operation that did not finish. Returns true if there was one.
    static bool recover(Scope scope, std::string_view app_id, EventSink& events);

private:
    void push(nlohmann::json action);
    void save();

    Scope                  scope_;
    std::string            app_id_;
    std::string            operation_;
    fs::path               file_;
    nlohmann::json         actions_ = nlohmann::json::array();
    std::set<fs::path>     backup_roots_;
    size_t                 backup_counter_ = 0;
    bool                   active_         = true;
};

fs::path transaction_file(Scope scope, std::string_view app_id);

} // namespace cyi
