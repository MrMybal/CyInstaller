#include "cyi/transaction.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/integration.hpp"
#include "cyi/platform.hpp"
#include "cyi/state.hpp"
#include "cyi/text.hpp"
#include "win_util.hpp"

namespace cyi {

using json = nlohmann::json;

namespace {

class NullSink final : public EventSink {
public:
    void start(std::string_view, std::string_view) override {}
    void step(std::string_view, StepStatus, std::string_view) override {}
    void progress(std::string_view, uint64_t, uint64_t) override {}
    void log(LogLevel, std::string_view) override {}
    void result(const json&) override {}
};

// Moves a file or folder, copying across volumes when needed.
void move_anywhere(const fs::path& from, const fs::path& to)
{
    fs::create_directories(to.parent_path());
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return;
    const DWORD err = GetLastError();
    if (err != ERROR_NOT_SAME_DEVICE) win::throw_error("cannot move " + path_to_utf8(from), err);
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    std::vector<std::string> errors;
    remove_tree(from, errors);
}

void execute(const json& a, EventSink& events)
{
    const std::string kind = a.value("kind", "");
    std::vector<std::string> errors;
    if (kind == "remove_tree") {
        remove_tree(path_from_utf8(a.at("path").get<std::string>()), errors);
    } else if (kind == "delete_file") {
        const fs::path p = path_from_utf8(a.at("path").get<std::string>());
        SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (!DeleteFileW(p.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)
            errors.push_back(path_to_utf8(p) + ": " + win::format_error(GetLastError()));
    } else if (kind == "remove_dir_if_empty") {
        RemoveDirectoryW(path_from_utf8(a.at("path").get<std::string>()).c_str());
    } else if (kind == "move") {
        const fs::path from = path_from_utf8(a.at("from").get<std::string>());
        const fs::path to   = path_from_utf8(a.at("to").get<std::string>());
        std::error_code ec;
        if (fs::exists(from, ec)) {
            remove_tree(to, errors);   // whatever replaced the original
            move_anywhere(from, to);
        }
    } else if (kind == "remove_integration") {
        remove_integration(a.at("integration"), events);
    } else if (kind == "restore_registry_key") {
        registry_restore({a.at("hive").get<std::string>(), a.at("key").get<std::string>()}, a.at("snapshot"));
    } else if (kind == "restore_registry_value") {
        const json& snap = a.at("snapshot");
        registry_value_restore({a.at("hive").get<std::string>(), a.at("key").get<std::string>()},
                               a.at("name").get<std::string>(),
                               snap.is_null() ? std::optional<json>() : std::optional<json>(snap));
    } else {
        throw Error(ExitCode::Error, "unknown undo action \"" + kind + "\"");
    }
    if (!errors.empty()) throw Error(ExitCode::RollbackFailed, errors.front());
}

bool run_actions(const json& actions, EventSink& events)
{
    bool ok = true;
    for (auto it = actions.rbegin(); it != actions.rend(); ++it) {
        try {
            execute(*it, events);
        } catch (const std::exception& e) {
            ok = false;
            events.log(LogLevel::Error, std::string("rollback: ") + e.what());
        }
    }
    return ok;
}

void remove_backups(const json& roots)
{
    for (const auto& r : roots) {
        std::vector<std::string> errors;
        remove_tree(path_from_utf8(r.get<std::string>()), errors);
    }
}

} // namespace

fs::path transaction_file(Scope scope, std::string_view app_id) { return app_state_dir(scope, app_id) / L"transaction.json"; }

Transaction::Transaction(Scope scope, std::string app_id, std::string operation)
    : scope_(scope), app_id_(std::move(app_id)), operation_(std::move(operation)), file_(transaction_file(scope_, app_id_))
{
    save();
}

Transaction::~Transaction()
{
    if (active_) {
        NullSink sink;
        try {
            rollback(sink);
        } catch (...) {
        }
    }
}

void Transaction::push(json action)
{
    actions_.push_back(std::move(action));
    save();
}

void Transaction::save()
{
    json roots = json::array();
    for (const auto& r : backup_roots_) roots.push_back(path_to_utf8(r));
    write_json_atomic(file_, {{"schema_version", 1},
                              {"operation", operation_},
                              {"pid", static_cast<int>(GetCurrentProcessId())},
                              {"started_at", utc_now_iso8601()},
                              {"backup_roots", roots},
                              {"actions", actions_}});
}

void Transaction::undo_remove_tree(const fs::path& p) { push({{"kind", "remove_tree"}, {"path", path_to_utf8(p)}}); }
void Transaction::undo_delete_file(const fs::path& p) { push({{"kind", "delete_file"}, {"path", path_to_utf8(p)}}); }
void Transaction::undo_remove_dir_if_empty(const fs::path& p)
{
    push({{"kind", "remove_dir_if_empty"}, {"path", path_to_utf8(p)}});
}
void Transaction::undo_remove_integration(const json& integration)
{
    push({{"kind", "remove_integration"}, {"integration", integration}});
}

void Transaction::undo_move(const fs::path& from, const fs::path& to)
{
    push({{"kind", "move"}, {"from", path_to_utf8(from)}, {"to", path_to_utf8(to)}});
}

void Transaction::undo_restore_registry_key(const std::string& hive, const std::string& key, const json& snapshot)
{
    push({{"kind", "restore_registry_key"}, {"hive", hive}, {"key", key}, {"snapshot", snapshot}});
}

void Transaction::undo_restore_registry_value(const std::string& hive, const std::string& key, const std::string& name,
                                              const json& snapshot)
{
    push({{"kind", "restore_registry_value"}, {"hive", hive}, {"key", key}, {"name", name}, {"snapshot", snapshot}});
}

void Transaction::backup_and_remove(const fs::path& target, const fs::path& backup_root)
{
    std::error_code ec;
    if (!fs::exists(target, ec) && !fs::is_symlink(target, ec)) return;
    if (backup_roots_.insert(backup_root).second) save();   // recorded before anything is moved there
    const fs::path backup = backup_root / std::to_wstring(++backup_counter_);
    SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
    move_anywhere(target, backup);
    push({{"kind", "move"}, {"from", path_to_utf8(backup)}, {"to", path_to_utf8(target)}});
}

void Transaction::commit()
{
    if (!active_) return;
    active_ = false;
    json roots = json::array();
    for (const auto& r : backup_roots_) roots.push_back(path_to_utf8(r));
    remove_backups(roots);
    std::error_code ec;
    fs::remove(file_, ec);
}

bool Transaction::rollback(EventSink& events)
{
    if (!active_) return true;
    active_       = false;
    const bool ok = run_actions(actions_, events);
    json roots    = json::array();
    for (const auto& r : backup_roots_) roots.push_back(path_to_utf8(r));
    if (ok) remove_backups(roots);   // keep the backups if something could not be restored
    std::error_code ec;
    fs::remove(file_, ec);
    return ok;
}

bool Transaction::recover(Scope scope, std::string_view app_id, EventSink& events)
{
    const fs::path file = transaction_file(scope, app_id);
    std::error_code ec;
    if (!fs::exists(file, ec)) return false;

    json journal;
    try {
        journal = read_json_file(file);
    } catch (const std::exception& e) {
        events.log(LogLevel::Error, std::string("unreadable transaction journal: ") + e.what());
        fs::rename(file, fs::path(file).concat(L".broken"), ec);
        return true;
    }
    events.log(LogLevel::Warn, "a previous \"" + journal.value("operation", std::string("?")) +
                                   "\" did not finish: undoing its changes");
    const bool ok = run_actions(journal.value("actions", json::array()), events);
    if (ok) remove_backups(journal.value("backup_roots", json::array()));
    fs::remove(file, ec);
    if (!ok) events.log(LogLevel::Error, "the previous operation could not be fully undone: run repair");
    return true;
}

} // namespace cyi
