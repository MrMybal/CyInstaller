#include "cyi/transaction.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/integration.hpp"
#include "cyi/platform.hpp"
#include "cyi/state.hpp"
#include "cyi/text.hpp"
#include "sys.hpp"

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
    if (sys::rename_path(from, to, true)) return;   // false: another volume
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
        std::string error;
        if (!sys::delete_file(p, error)) errors.push_back(path_to_utf8(p) + ": " + error);
    } else if (kind == "remove_dir_if_empty") {
        sys::remove_empty_directory(path_from_utf8(a.at("path").get<std::string>()));
    } else if (kind == "move") {
        const fs::path from = path_from_utf8(a.at("from").get<std::string>());
        const fs::path to   = path_from_utf8(a.at("to").get<std::string>());
        std::error_code ec;
        if (fs::exists(from, ec) || fs::is_symlink(from, ec)) {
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

// Deletes backup folders, and their parent (the backup root) when nothing else is left in it.
void remove_backup_dirs(const json& dirs, bool with_parent)
{
    for (const auto& d : dirs) {
        if (!d.is_string()) continue;
        const fs::path           dir = path_from_utf8(d.get<std::string>());
        std::vector<std::string> errors;
        remove_tree(dir, errors);
        if (with_parent) sys::remove_empty_directory(dir.parent_path());
    }
}

std::string random_id()
{
    uint8_t bytes[6];
    sys::random_bytes(bytes, sizeof(bytes));
    std::string out;
    for (const uint8_t b : bytes) {
        static const char hex[] = "0123456789abcdef";
        out += hex[b >> 4];
        out += hex[b & 15];
    }
    return out;
}

// What a journal file holds.
struct Journal {
    std::string operation    = "?";
    json        actions      = json::array();
    json        backup_dirs  = json::array();   // one folder per transaction (deleted with its empty parent)
    json        backup_roots = json::array();   // journals written before the per-transaction folders
    bool        committed    = false;
};

std::string read_all(const fs::path& file)
{
    std::FILE* in = sys::open_file(file, "rb");
    if (!in) throw Error(ExitCode::Error, "cannot read " + path_to_utf8(file));
    std::string out;
    char        buf[1 << 15];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), in)) > 0;) out.append(buf, n);
    std::fclose(in);
    return out;
}

// Reads a journal: one JSON object per line (a last line cut by a power loss is ignored), or the
// single JSON document of the first engines. Throws when it cannot be understood.
Journal read_journal(const fs::path& file)
{
    const std::string bytes = read_all(file);
    Journal           j;
    if (const json whole = json::parse(bytes, nullptr, false); whole.is_object() && whole.contains("actions")) {
        j.operation = whole.value("operation", json("?")).is_string() ? whole.value("operation", std::string("?")) : "?";
        if (whole["actions"].is_array()) j.actions = whole["actions"];
        if (whole.contains("backup_roots") && whole["backup_roots"].is_array()) j.backup_roots = whole["backup_roots"];
        return j;
    }
    bool   header = false;
    size_t pos    = 0;
    while (pos < bytes.size()) {
        const size_t end      = bytes.find('\n', pos);
        const bool   complete = end != std::string::npos;
        const std::string_view text(bytes.data() + pos, (complete ? end : bytes.size()) - pos);
        pos = complete ? end + 1 : bytes.size();
        if (text.find_first_not_of(" \r\t") == std::string_view::npos) continue;
        const json line = json::parse(text, nullptr, false);
        if (!line.is_object()) {
            if (pos >= bytes.size()) break;   // the record being written when the power went off
            throw Error(ExitCode::Error, "damaged record in " + path_to_utf8(file));
        }
        if (!header) {
            header = true;
            if (line.contains("operation") && line["operation"].is_string()) j.operation = line["operation"].get<std::string>();
        } else if (line.contains("action") && line["action"].is_object()) {
            j.actions.push_back(line["action"]);
        } else if (line.contains("backup_dir") && line["backup_dir"].is_string()) {
            j.backup_dirs.push_back(line["backup_dir"]);
        } else if (line.contains("committed") && line["committed"].is_boolean() && line["committed"].get<bool>()) {
            j.committed = true;
        }
    }
    if (!header && bytes.find_first_not_of(" \r\n\t") != std::string::npos)
        throw Error(ExitCode::Error, "unreadable journal " + path_to_utf8(file));
    return j;
}

// A journal that cannot be used anymore is kept aside under another name, for diagnosis.
void set_aside(const fs::path& file, const wchar_t* name)
{
    std::error_code ec;
    fs::path        aside = file;
    aside.replace_filename(name);
    fs::remove(aside, ec);
    fs::rename(file, aside, ec);
    if (ec) fs::remove(file, ec);
}

} // namespace

fs::path transaction_file(Scope scope, std::string_view app_id) { return app_state_dir(scope, app_id) / L"transaction.json"; }

Transaction::Transaction(Scope scope, std::string app_id, std::string operation)
    : scope_(scope), app_id_(std::move(app_id)), operation_(std::move(operation)), id_(random_id()),
      file_(transaction_file(scope_, app_id_))
{
    fs::create_directories(file_.parent_path());
    std::error_code ec;
    fs::remove(file_, ec);   // never appended to what an older operation left (recover comes first)
    append({{"schema_version", 2},
            {"operation", operation_},
            {"pid", static_cast<int>(current_process_id())},
            {"started_at", utc_now_iso8601()},
            {"id", id_}});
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

// One record: appended, then written to the disk before the caller goes on. The file is not kept
// open: nothing prevents the next engine from reading or deleting the journal of one that died.
void Transaction::append(const json& line)
{
    const std::string text = line.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    std::FILE*        out  = sys::open_file(file_, "ab");
    bool              ok   = out && std::fwrite(text.data(), 1, text.size(), out) == text.size();
    ok                     = out && sys::sync_file(out) && ok;
    if (out) ok = std::fclose(out) == 0 && ok;
    if (!ok) throw Error(ExitCode::Error, "cannot write the journal " + path_to_utf8(file_));
}

void Transaction::push(json action)
{
    append({{"action", action}});
    actions_.push_back(std::move(action));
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
    // A folder of its own: what an earlier operation left under the same root (a file that was
    // locked, backups kept after an incomplete rollback) is never in the way.
    const fs::path dir = backup_root / widen(id_);
    if (backup_dirs_.insert(dir).second) append({{"backup_dir", path_to_utf8(dir)}});   // recorded before anything is moved there
    const fs::path backup = dir / std::to_wstring(++backup_counter_);
    sys::clear_readonly(target);
    // The restoration is recorded first: undoing a move that did not happen does nothing, while a
    // move that is not recorded yet would be lost by a crash.
    push({{"kind", "move"}, {"from", path_to_utf8(backup)}, {"to", path_to_utf8(target)}});
    move_anywhere(target, backup);
}

void Transaction::remove_backups() noexcept
{
    try {
        json dirs = json::array();
        for (const auto& d : backup_dirs_) dirs.push_back(path_to_utf8(d));
        remove_backup_dirs(dirs, true);
    } catch (...) {
    }
}

void Transaction::commit()
{
    if (!active_) return;
    active_ = false;
    // The operation is done from the moment the journal says so (or is gone): a crash while the
    // backups are deleted, which may take a while, leaves backups to delete and nothing to undo.
    bool marked = true;
    try {
        append({{"committed", true}});
    } catch (const std::exception&) {
        marked = false;
    }
    std::error_code ec;
    if (!marked) fs::remove(file_, ec);
    remove_backups();
    fs::remove(file_, ec);
}

bool Transaction::rollback(EventSink& events)
{
    if (!active_) return true;
    active_       = false;
    const bool ok = run_actions(actions_, events);
    if (ok) {
        remove_backups();
        std::error_code ec;
        fs::remove(file_, ec);
    } else {
        // The backups stay (repair may need them). The journal is kept aside and never replayed:
        // a second pass could delete what the first one restored.
        set_aside(file_, L"transaction.failed.json");
    }
    return ok;
}

bool Transaction::recover(Scope scope, std::string_view app_id, EventSink& events)
{
    const fs::path  file = transaction_file(scope, app_id);
    std::error_code ec;
    if (!fs::exists(file, ec)) return false;

    Journal journal;
    try {
        journal = read_journal(file);
    } catch (const std::exception& e) {
        events.log(LogLevel::Error, std::string("unreadable transaction journal: ") + e.what());
        set_aside(file, L"transaction.broken.json");
        return true;
    }
    if (journal.committed) {   // the operation had succeeded: only its backups were left
        remove_backup_dirs(journal.backup_dirs, true);
        fs::remove(file, ec);
        return false;
    }
    events.log(LogLevel::Warn, "a previous \"" + journal.operation + "\" did not finish: undoing its changes");
    const bool ok = run_actions(journal.actions, events);
    if (ok) {
        remove_backup_dirs(journal.backup_dirs, true);
        remove_backup_dirs(journal.backup_roots, false);
        fs::remove(file, ec);
    } else {
        set_aside(file, L"transaction.failed.json");
        events.log(LogLevel::Error, "the previous operation could not be fully undone: run repair");
    }
    return true;
}

} // namespace cyi
