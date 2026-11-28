#include "cyi/integration.hpp"

#include "cyi/error.hpp"
#include "cyi/options.hpp"
#include "cyi/platform.hpp"
#include "cyi/text.hpp"
#include "cyi/transaction.hpp"
#include "op_common.hpp"
#include "sys.hpp"

#include <algorithm>
#include <cctype>

namespace cyi {

using json = nlohmann::json;

namespace {

const std::string kClasses = "Software/Classes/";

RegistryLocation loc_of(const json& record) { return {record.value("hive", "HKCU"), record.value("key", "")}; }

json registry_record(const char* type, const RegistryLocation& loc)
{
    return {{"type", type}, {"hive", loc.hive}, {"key", loc.key}};
}

// "C:/x/app.exe,1" -> path + index.
std::pair<fs::path, int> split_icon(const std::string& resolved)
{
    const size_t comma = resolved.find_last_of(',');
    if (comma != std::string::npos && comma + 1 < resolved.size() &&
        std::all_of(resolved.begin() + static_cast<std::ptrdiff_t>(comma) + 1, resolved.end(),
                    [](char c) { return (c >= '0' && c <= '9') || c == '-'; }))
    {
        try {
            return {path_from_utf8(resolved.substr(0, comma)), std::stoi(resolved.substr(comma + 1))};
        } catch (const std::exception&) {   // "x,-" or a number that does not fit: part of the path then
        }
    }
    return {path_from_utf8(resolved), 0};
}

// Windows-style path text for registry values ("C:\x\y").
std::string native(const std::string& text)
{
    std::string s = text;
    // Only convert what looks like a path: leave URLs and switches alone.
    if (s.size() > 2 && s[1] == ':') std::replace(s.begin(), s.end(), '/', '\\');
    return s;
}

// Converts forward slashes inside quoted absolute paths of a command line ("C:/a/b.exe" "%1").
std::string native_command(const std::string& command)
{
    std::string out = command;
    for (size_t i = 0; i + 2 < out.size(); ++i) {
        if (out[i + 1] == ':' && (out[i + 2] == '/' || out[i + 2] == '\\') && std::isalpha(static_cast<unsigned char>(out[i]))) {
            for (size_t j = i; j < out.size() && out[j] != '"' && out[j] != ' '; ++j)
                if (out[j] == '/') out[j] = '\\';
        }
    }
    return out;
}

std::string normalize_path_entry(std::string s)
{
    while (!s.empty() && (s.back() == ' ' || s.back() == '\\' || s.back() == '/')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    std::replace(s.begin(), s.end(), '/', '\\');
    return to_lower_ascii(s);
}

std::vector<std::string> split_path_var(const std::string& value)
{
    std::vector<std::string> parts;
    size_t                   start = 0;
    while (start <= value.size()) {
        size_t end = value.find(';', start);
        if (end == std::string::npos) end = value.size();
        if (end > start) parts.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

bool path_var_contains(const std::string& value, const std::string& dir)
{
    const std::string wanted = normalize_path_entry(dir);
    for (const auto& p : split_path_var(value))
        if (normalize_path_entry(p) == wanted) return true;
    return false;
}

void delete_key_if_empty(const RegistryLocation& loc)
{
    if (registry_key_exists(loc) && registry_key_is_empty(loc)) delete_registry_key(loc);
}

RegistryLocation parent_of(const RegistryLocation& loc)
{
    const size_t slash = loc.key.find_last_of('/');
    return {loc.hive, slash == std::string::npos ? "" : loc.key.substr(0, slash)};
}

// Records an integration. Its removal is added to the transaction only if it did not exist before:
// re-applying integrations (repair, modify) must not undo what was already there.
void record(std::vector<json>& records, Transaction& tx, json r, bool existed)
{
    if (!existed) tx.undo_remove_integration(r);
    records.push_back(std::move(r));
}

// File associations, URL protocols and PATH on Linux (desktop_* functions of the platform).
void apply_desktop_integrations(const IntegrationContext& c, std::vector<json>& records, Transaction& tx, EventSink& events)
{
    const Manifest& m = c.manifest;
    DesktopHandler  base;
    base.app_id   = m.app.id;
    base.app_name = m.app.name;
    const auto take = [&](DesktopResult r) {
        for (auto& rec : r.records) record(records, tx, std::move(rec), false);   // written now: undone on failure
        for (const auto& w : r.warnings) events.log(LogLevel::Warn, w);
    };
    bool assoc_changed = false;
    for (const auto& f : m.file_associations) {
        if (!evaluate_condition(f.when, c.options)) continue;
        DesktopHandler h = base;
        h.command        = widen(c.vars.resolve(f.command));
        if (!f.icon.empty()) h.icon = split_icon(c.vars.resolve(f.icon)).first;
        take(desktop_file_association(c.scope, h, f.extension, f.prog_id, f.description.empty() ? m.app.name : c.vars.resolve(f.description)));
        assoc_changed = true;
    }
    for (const auto& u : m.url_protocols) {
        if (!evaluate_condition(u.when, c.options)) continue;
        DesktopHandler h = base;
        h.command        = widen(c.vars.resolve(u.command));
        take(desktop_url_scheme(c.scope, h, u.scheme));
        assoc_changed = true;
    }
    if (assoc_changed) notify_associations_changed();
    for (const auto& p : m.path_env) {
        if (!evaluate_condition(p.when, c.options)) continue;
        for (const auto& d : p.dirs) take(desktop_path_links(c.scope, c.vars.resolve_path(d)));
    }
}

} // namespace

void apply_integrations(const IntegrationContext& c, std::vector<json>& records, Transaction& tx, EventSink& events)
{
    const Manifest&    m  = c.manifest;
    const KnownFolders kf = known_folders(c.scope);

    // Shortcuts.
    for (const auto& s : m.shortcuts) {
        if (!evaluate_condition(s.when, c.options)) continue;
        ShortcutSpec spec;
        spec.link      = detail::shortcut_folder(kf, s.location) / widen(c.vars.resolve(s.name) + shortcut_extension());
        spec.target    = c.vars.resolve_path(s.target);
        spec.arguments = widen(c.vars.resolve(s.args));
        if (!s.working_dir.empty()) spec.working_dir = c.vars.resolve_path(s.working_dir);
        if (!s.icon.empty()) std::tie(spec.icon, spec.icon_index) = split_icon(c.vars.resolve(s.icon));
        spec.description = widen(s.description.empty() ? m.app.description.get(c.lang) : c.vars.resolve(s.description));
        json r = {{"type", "shortcut"}, {"path", path_to_utf8(spec.link)}};
        const bool existed = integration_present(r);
        create_shortcut(spec);
        record(records, tx, std::move(r), existed);
        events.log(LogLevel::Debug, "shortcut " + path_to_utf8(spec.link));
    }

    const std::string main_icon =
        native(c.vars.resolve("{install_dir}/") + m.target().main_executable) + ",0";

    if (!uses_registry_integrations()) {   // Linux: freedesktop.org files (platform)
        apply_desktop_integrations(c, records, tx, events);
    } else {
    // File associations: our ProgID, listed in OpenWithProgids; default handler only if there is none.
    bool assoc_changed = false;
    for (const auto& f : m.file_associations) {
        if (!evaluate_condition(f.when, c.options)) continue;
        const RegistryLocation prog = registry_location(c.scope, kClasses + f.prog_id);
        const bool prog_existed     = registry_key_exists(prog);
        registry_set_string(prog, "", f.description.empty() ? m.app.name : c.vars.resolve(f.description));
        registry_set_string({prog.hive, prog.key + "/DefaultIcon"}, "",
                            f.icon.empty() ? main_icon : native(c.vars.resolve(f.icon)));
        registry_set_string({prog.hive, prog.key + "/shell/open/command"}, "", native_command(c.vars.resolve(f.command)));
        record(records, tx, registry_record("registry_key", prog), prog_existed);

        const RegistryLocation ext  = registry_location(c.scope, kClasses + f.extension);
        const RegistryLocation owp  = {ext.hive, ext.key + "/OpenWithProgids"};
        const bool owp_existed      = registry_value_exists(owp, f.prog_id);
        registry_set_string(owp, f.prog_id, "");
        json owp_record             = registry_record("registry_value", owp);
        owp_record["name"]          = f.prog_id;
        owp_record["cleanup_parent"] = true;
        record(records, tx, std::move(owp_record), owp_existed);

        const auto current = registry_get_string(ext, "");
        if (!current || current->empty()) {
            registry_set_string(ext, "", f.prog_id);
            json def       = registry_record("file_assoc_default", ext);
            def["prog_id"] = f.prog_id;
            record(records, tx, std::move(def), false);
        } else if (*current == f.prog_id) {
            json def       = registry_record("file_assoc_default", ext);
            def["prog_id"] = f.prog_id;
            record(records, tx, std::move(def), true);
        } else {
            events.log(LogLevel::Info, f.extension + " is already opened by " + *current +
                                           ": " + m.app.name + " is added to \"Open with\"");
        }
        assoc_changed = true;
    }
    if (assoc_changed) notify_associations_changed();

    // URL protocols: never take over a scheme registered by someone else.
    for (const auto& u : m.url_protocols) {
        if (!evaluate_condition(u.when, c.options)) continue;
        const RegistryLocation key     = registry_location(c.scope, kClasses + u.scheme);
        const bool             existed = registry_key_exists(key);
        if (existed) {
            const auto owner = registry_get_string(key, "CyInstallerApp");
            if (!owner || *owner != m.app.id) {
                events.log(LogLevel::Warn, "URL scheme \"" + u.scheme + ":\" is already registered by another application: skipped");
                continue;
            }
        }
        registry_set_string(key, "", "URL:" + (u.description.empty() ? m.app.name : c.vars.resolve(u.description)));
        registry_set_string(key, "URL Protocol", "");
        registry_set_string(key, "CyInstallerApp", m.app.id);
        registry_set_string({key.hive, key.key + "/shell/open/command"}, "", native_command(c.vars.resolve(u.command)));
        record(records, tx, registry_record("registry_key", key), existed);
    }

    // PATH.
    bool env_changed = false;
    for (const auto& p : m.path_env) {
        if (!evaluate_condition(p.when, c.options)) continue;
        const RegistryLocation env = environment_location(c.scope);
        for (const auto& d : p.dirs) {
            const std::string dir     = narrow(c.vars.resolve_path(d).wstring());
            // A Path that exists but cannot be read as text is never replaced by this one folder.
            const auto        read    = registry_get_string(env, "Path");
            if (!read && registry_value_exists(env, "Path"))
                throw Error(ExitCode::Error, "the PATH variable cannot be read: it is left untouched");
            std::string       current = read.value_or("");
            json              r       = registry_record("path_env", env);
            r["dir"]                  = dir;
            const bool existed        = path_var_contains(current, dir);
            if (!existed) {
                if (!current.empty() && current.back() != ';') current += ';';
                registry_set_string(env, "Path", current + dir, true);
                env_changed = true;
            }
            record(records, tx, std::move(r), existed);
        }
    }
    if (env_changed) notify_environment_changed();
    }

    // Custom registry values (kept in registry.json on Linux, see platform_linux.cpp).
    for (const auto& g : m.registry) {
        if (!evaluate_condition(g.when, c.options)) continue;
        const RegistryLocation key     = registry_location(c.scope, c.vars.resolve(g.key));
        const bool             present = registry_key_exists(key);
        // A key this installation created at an earlier operation is still its own.
        const bool owned = present && c.previous &&
                           std::any_of(c.previous->begin(), c.previous->end(), [&](const json& old) {
                               return old.is_object() && old.value("type", "") == "registry_key" && old.value("hive", "") == key.hive &&
                                      iequals(old.value("key", ""), key.key);
                           });
        if (owned)
            if (auto snap = registry_snapshot(key)) tx.undo_restore_registry_key(key.hive, key.key, *snap);
        const bool existed = present && !owned;
        for (const auto& [name, value] : g.values.items()) {
            const bool value_existed = existed && registry_value_exists(key, name);
            if (value.is_number_integer()) {
                const int64_t v = value.get<int64_t>();
                if (v >= 0 && v <= UINT32_MAX) registry_set_dword(key, name, static_cast<uint32_t>(v));
                else registry_set_string(key, name, std::to_string(v));
            } else {
                registry_set_string(key, name, native(c.vars.resolve(value.get<std::string>())));
            }
            if (existed) {
                json r    = registry_record("registry_value", key);
                r["name"] = name;
                record(records, tx, std::move(r), value_existed);
            }
        }
        if (!existed) record(records, tx, registry_record("registry_key", key), owned);
    }
}

void remove_integration(const json& r, EventSink& events)
{
    const std::string type = r.value("type", "");
    if (type == "shortcut") {
        const fs::path link = path_from_utf8(r.value("path", ""));
        std::string error;
        if (!sys::delete_file(link, error))
            events.log(LogLevel::Warn, "cannot delete shortcut " + path_to_utf8(link));
    } else if (type == "registry_key") {
        delete_registry_key(loc_of(r));
    } else if (type == "registry_value") {
        const RegistryLocation loc = loc_of(r);
        registry_delete_value(loc, r.value("name", ""));
        delete_key_if_empty(loc);
        if (r.value("cleanup_parent", false)) delete_key_if_empty(parent_of(loc));
    } else if (type == "file_assoc_default") {
        const RegistryLocation loc     = loc_of(r);
        const auto             current = registry_get_string(loc, "");
        if (current && *current == r.value("prog_id", "")) registry_delete_value(loc, "");
        delete_key_if_empty(loc);
        notify_associations_changed();
    } else if (type == "path_env") {
        const RegistryLocation loc     = loc_of(r);
        const auto             read    = registry_get_string(loc, "Path");
        if (!read) return;   // absent, or not readable as text: nothing of ours to remove safely
        const std::string      current = *read;
        const std::string      dir     = normalize_path_entry(r.value("dir", ""));
        std::string            updated;
        for (const auto& p : split_path_var(current)) {
            if (normalize_path_entry(p) == dir) continue;
            if (!updated.empty()) updated += ';';
            updated += p;
        }
        if (updated != current) {
            registry_set_string(loc, "Path", updated, true);
            notify_environment_changed();
        }
    } else if (type == "file" || type == "mime_default") {
        remove_desktop_record(r);
        if (type == "file" && r.value("path", "").find("/mime/packages/") != std::string::npos) notify_associations_changed();
    } else {
        events.log(LogLevel::Warn, "unknown integration type \"" + type + "\" left in place");
    }
}

void remove_integration_undoable(const json& r, Transaction& tx, const fs::path& backup_root, EventSink& events)
{
    const std::string      type = r.value("type", "");
    const RegistryLocation loc  = loc_of(r);
    if (type == "shortcut" || type == "file") {
        tx.backup_and_remove(path_from_utf8(r.value("path", "")), backup_root);
        return;
    }
    if (type == "registry_key") {
        if (auto snap = registry_snapshot(loc)) tx.undo_restore_registry_key(loc.hive, loc.key, *snap);
    } else if (type == "registry_value") {
        // The key may disappear with its last value, and the parent with it: save the parent.
        const RegistryLocation saved = r.value("cleanup_parent", false) ? parent_of(loc) : loc;
        if (auto snap = registry_snapshot(saved)) tx.undo_restore_registry_key(saved.hive, saved.key, *snap);
    } else if (type == "file_assoc_default") {
        if (auto snap = registry_snapshot(loc)) tx.undo_restore_registry_key(loc.hive, loc.key, *snap);
    } else if (type == "path_env") {
        const auto snap = registry_value_snapshot(loc, "Path");
        tx.undo_restore_registry_value(loc.hive, loc.key, "Path", snap ? *snap : json());
    }
    remove_integration(r, events);
}

bool integration_present(const json& r)
{
    const std::string type = r.value("type", "");
    if (type == "shortcut") {
        std::error_code ec;
        return fs::exists(path_from_utf8(r.value("path", "")), ec);
    }
    if (type == "registry_key") return registry_key_exists(loc_of(r));
    if (type == "registry_value") return registry_value_exists(loc_of(r), r.value("name", ""));
    if (type == "path_env") return path_var_contains(registry_get_string(loc_of(r), "Path").value_or(""), r.value("dir", ""));
    if (type == "file" || type == "mime_default") return desktop_record_present(r);
    return true;   // file_assoc_default: the user may legitimately pick another default application
}

std::string describe_integration(const json& r)
{
    const std::string type = r.value("type", "");
    if (type == "shortcut") return "shortcut " + r.value("path", "");
    if (type == "path_env") return "PATH entry " + r.value("dir", "");
    if (type == "file") return "file " + r.value("path", "");
    if (type == "mime_default") return "default handler of " + r.value("mime", "");
    if (type == "registry_value") return "registry value " + r.value("hive", "") + "/" + r.value("key", "") + " : " + r.value("name", "");
    return type + " " + r.value("hive", "") + "/" + r.value("key", "");
}

} // namespace cyi
