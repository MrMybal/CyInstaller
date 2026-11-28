#include "cyi/manifest.hpp"
#include "cyi/portable.hpp"
#include "cyi/debian.hpp"
#include "cyi/archive.hpp"

#include "cyi/prereq.hpp"
#include "cyi/text.hpp"

#include <algorithm>
#include <fstream>
#include <regex>
#include <set>

namespace cyi {

// ---------------------------------------------------------------------------
// Enum conversions
// ---------------------------------------------------------------------------

std::string_view to_string(Scope s) noexcept { return s == Scope::User ? "user" : "machine"; }

std::optional<Scope> scope_from_string(std::string_view s) noexcept
{
    if (s == "user") return Scope::User;
    if (s == "machine") return Scope::Machine;
    return std::nullopt;
}

std::string_view to_string(PathCategory c) noexcept
{
    switch (c) {
    case PathCategory::Install:   return "install";
    case PathCategory::Config:    return "config";
    case PathCategory::Data:      return "data";
    case PathCategory::Cache:     return "cache";
    case PathCategory::Logs:      return "logs";
    case PathCategory::UserFiles: return "user_files";
    }
    return "data";
}

std::optional<PathCategory> path_category_from_string(std::string_view s) noexcept
{
    if (s == "install") return PathCategory::Install;
    if (s == "config") return PathCategory::Config;
    if (s == "data") return PathCategory::Data;
    if (s == "cache") return PathCategory::Cache;
    if (s == "logs") return PathCategory::Logs;
    if (s == "user_files") return PathCategory::UserFiles;
    return std::nullopt;
}

std::string_view to_string(OptionType t) noexcept
{
    switch (t) {
    case OptionType::Bool:        return "bool";
    case OptionType::String:      return "string";
    case OptionType::Int:         return "int";
    case OptionType::Number:      return "number";
    case OptionType::Choice:      return "choice";
    case OptionType::MultiChoice: return "multi_choice";
    case OptionType::Path:        return "path";
    case OptionType::Text:        return "text";
    }
    return "string";
}

std::optional<OptionType> option_type_from_string(std::string_view s) noexcept
{
    if (s == "bool") return OptionType::Bool;
    if (s == "string") return OptionType::String;
    if (s == "int") return OptionType::Int;
    if (s == "number") return OptionType::Number;
    if (s == "choice") return OptionType::Choice;
    if (s == "multi_choice") return OptionType::MultiChoice;
    if (s == "path") return OptionType::Path;
    if (s == "text") return OptionType::Text;
    return std::nullopt;
}

std::string_view to_string(ShortcutLocation l) noexcept
{
    switch (l) {
    case ShortcutLocation::StartMenu: return "start_menu";
    case ShortcutLocation::Desktop:   return "desktop";
    case ShortcutLocation::Startup:   return "startup";
    }
    return "start_menu";
}

std::optional<ShortcutLocation> shortcut_location_from_string(std::string_view s) noexcept
{
    if (s == "start_menu") return ShortcutLocation::StartMenu;
    if (s == "desktop") return ShortcutLocation::Desktop;
    if (s == "startup") return ShortcutLocation::Startup;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// LocalizedText
// ---------------------------------------------------------------------------

LocalizedText LocalizedText::from_json(const json& j)
{
    LocalizedText t;
    if (j.is_string()) {
        t.values[""] = j.get<std::string>();
    } else if (j.is_object()) {
        for (const auto& [lang, value] : j.items())
            if (value.is_string()) t.values[to_lower_ascii(lang)] = value.get<std::string>();
    }
    return t;
}

std::string LocalizedText::get(std::string_view lang) const
{
    if (values.empty()) return {};
    for (std::string_view key : {lang, std::string_view("en"), std::string_view("")}) {
        if (auto it = values.find(std::string(key)); it != values.end()) return it->second;
    }
    return values.begin()->second;
}

const OptionDef* Manifest::find_option(std::string_view id) const noexcept
{
    for (const auto& o : options)
        if (o.id == id) return &o;
    return nullptr;
}

const ComponentDef* Manifest::find_component(std::string_view id) const noexcept
{
    for (const auto& c : components)
        if (c.id == id) return &c;
    return nullptr;
}

const HookDef* Manifest::find_hook(std::string_view name) const noexcept
{
    auto it = hooks.find(std::string(name));
    return it == hooks.end() ? nullptr : &it->second;
}

const OptionPage* Manifest::find_page(std::string_view id) const noexcept
{
    for (const auto& p : option_pages)
        if (p.id == id) return &p;
    return nullptr;
}

std::string ManifestLoadResult::error_summary() const
{
    std::string out;
    for (const auto& d : diagnostics) {
        if (d.severity != Diagnostic::Severity::Error) continue;
        if (!out.empty()) out += '\n';
        out += (d.pointer.empty() ? "/" : d.pointer) + ": " + d.message;
    }
    return out;
}

bool is_valid_app_id(std::string_view id) noexcept
{
    if (id.size() < 3 || id.size() > 64) return false;
    const auto ok_char = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
    };
    if (!std::all_of(id.begin(), id.end(), ok_char)) return false;
    if (id.find('.') == std::string_view::npos) return false;   // "<publisher>.<name>"
    return id.front() != '.' && id.front() != '-' && id.back() != '.' && id.back() != '-' &&
           id.find("..") == std::string_view::npos;
}

// ---------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------

namespace {

class Reader {
public:
    std::vector<Diagnostic> diags;

    void error(const std::string& ptr, const std::string& msg)
    {
        diags.push_back({Diagnostic::Severity::Error, ptr, msg});
    }
    void warning(const std::string& ptr, const std::string& msg)
    {
        diags.push_back({Diagnostic::Severity::Warning, ptr, msg});
    }
    bool has_errors() const
    {
        return std::any_of(diags.begin(), diags.end(),
                           [](const Diagnostic& d) { return d.severity == Diagnostic::Severity::Error; });
    }

    // Returns the member or nullptr. Reports an error if `required` and missing.
    const json* member(const json& obj, const std::string& key, const std::string& ptr, bool required)
    {
        if (obj.is_object()) {
            if (auto it = obj.find(key); it != obj.end() && !it->is_null()) return &*it;
        }
        if (required) error(ptr + "/" + key, "required field is missing");
        return nullptr;
    }

    const json* object(const json& obj, const std::string& key, const std::string& ptr, bool required = false)
    {
        const json* m = member(obj, key, ptr, required);
        if (m && !m->is_object()) {
            error(ptr + "/" + key, "must be an object");
            return nullptr;
        }
        return m;
    }

    const json* array(const json& obj, const std::string& key, const std::string& ptr, bool required = false)
    {
        const json* m = member(obj, key, ptr, required);
        if (m && !m->is_array()) {
            error(ptr + "/" + key, "must be an array");
            return nullptr;
        }
        return m;
    }

    std::string string(const json& obj, const std::string& key, const std::string& ptr, bool required = false,
                       const std::string& fallback = {})
    {
        const json* m = member(obj, key, ptr, required);
        if (!m) return fallback;
        if (!m->is_string()) {
            error(ptr + "/" + key, "must be a string");
            return fallback;
        }
        return m->get<std::string>();
    }

    bool boolean(const json& obj, const std::string& key, const std::string& ptr, bool fallback)
    {
        const json* m = member(obj, key, ptr, false);
        if (!m) return fallback;
        if (!m->is_boolean()) {
            error(ptr + "/" + key, "must be true or false");
            return fallback;
        }
        return m->get<bool>();
    }

    int integer(const json& obj, const std::string& key, const std::string& ptr, int fallback)
    {
        const json* m = member(obj, key, ptr, false);
        if (!m) return fallback;
        if (!m->is_number_integer()) {
            error(ptr + "/" + key, "must be an integer");
            return fallback;
        }
        return m->get<int>();
    }

    std::optional<double> number(const json& obj, const std::string& key, const std::string& ptr)
    {
        const json* m = member(obj, key, ptr, false);
        if (!m) return std::nullopt;
        if (!m->is_number()) {
            error(ptr + "/" + key, "must be a number");
            return std::nullopt;
        }
        return m->get<double>();
    }

    std::vector<std::string> strings(const json& obj, const std::string& key, const std::string& ptr)
    {
        std::vector<std::string> out;
        const json* m = array(obj, key, ptr);
        if (!m) return out;
        for (size_t i = 0; i < m->size(); ++i) {
            if (!(*m)[i].is_string()) {
                error(ptr + "/" + key + "/" + std::to_string(i), "must be a string");
                continue;
            }
            out.push_back((*m)[i].get<std::string>());
        }
        return out;
    }

    LocalizedText text(const json& obj, const std::string& key, const std::string& ptr, bool required = false)
    {
        const json* m = member(obj, key, ptr, required);
        if (!m) return {};
        if (!m->is_string() && !m->is_object()) {
            error(ptr + "/" + key, "must be a string or an object of translations");
            return {};
        }
        return LocalizedText::from_json(*m);
    }

    void unknown_keys(const json& obj, const std::string& ptr, std::initializer_list<std::string_view> known)
    {
        if (!obj.is_object()) return;
        for (const auto& [key, value] : obj.items()) {
            if (std::find(known.begin(), known.end(), key) == known.end())
                warning(ptr + "/" + key, "unknown field (ignored)");
        }
    }
};

void parse_condition(Reader& r, const json& cond, const std::string& ptr)
{
    if (!cond.is_object()) {
        r.error(ptr, "condition must be an object");
        return;
    }
    if (cond.contains("all") || cond.contains("any")) {
        const char* key = cond.contains("all") ? "all" : "any";
        const json& list = cond[key];
        if (!list.is_array()) {
            r.error(ptr + "/" + key, "must be an array of conditions");
            return;
        }
        for (size_t i = 0; i < list.size(); ++i) parse_condition(r, list[i], ptr + "/" + key + "/" + std::to_string(i));
    } else if (cond.contains("not")) {
        parse_condition(r, cond["not"], ptr + "/not");
    } else if (cond.contains("option")) {
        if (!cond["option"].is_string()) r.error(ptr + "/option", "must be a string");
        if (!cond.contains("equals") && !cond.contains("in"))
            r.error(ptr, "condition needs \"equals\" or \"in\"");
        if (cond.contains("in") && !cond["in"].is_array()) r.error(ptr + "/in", "must be an array");
    } else {
        r.error(ptr, "unknown condition (expected option/equals, option/in, all, any or not)");
    }
}

// Collects option ids referenced by conditions.
void collect_condition_options(const json& cond, std::set<std::string>& out)
{
    if (!cond.is_object()) return;
    if (auto it = cond.find("option"); it != cond.end() && it->is_string()) out.insert(it->get<std::string>());
    for (const char* key : {"all", "any"})
        if (auto it = cond.find(key); it != cond.end() && it->is_array())
            for (const auto& c : *it) collect_condition_options(c, out);
    if (auto it = cond.find("not"); it != cond.end()) collect_condition_options(*it, out);
}

// "option": "<id>" is shorthand for "when": { "option": "<id>", "equals": true }.
// `default_option` applies when neither "when" nor "option" is given.
json read_when(Reader& r, const json& obj, const std::string& ptr, const char* default_option = nullptr)
{
    if (default_option && !obj.contains("when") && !obj.contains("option"))
        return json{{"option", default_option}, {"equals", true}};
    json when;
    if (const json* w = r.member(obj, "when", ptr, false)) {
        parse_condition(r, *w, ptr + "/when");
        when = *w;
    }
    if (const json* o = r.member(obj, "option", ptr, false)) {
        if (!o->is_string()) {
            r.error(ptr + "/option", "must be an option id");
        } else {
            json shorthand = {{"option", o->get<std::string>()}, {"equals", true}};
            when           = when.is_null() ? shorthand : json{{"all", json::array({when, shorthand})}};
        }
    }
    return when;
}

bool default_matches_type(const OptionDef& o)
{
    const json& d = o.default_value;
    switch (o.type) {
    case OptionType::Bool:   return d.is_boolean();
    case OptionType::Int:    return d.is_number_integer();
    case OptionType::Number: return d.is_number();
    case OptionType::MultiChoice:
        return d.is_array() && std::all_of(d.begin(), d.end(), [](const json& v) { return v.is_string(); });
    default: return d.is_string();
    }
}

void parse_options(Reader& r, const json& doc, Manifest& m)
{
    const json* opts = r.array(doc, "options", "");
    if (!opts) return;
    std::set<std::string> ids;
    static const std::regex id_re("^[a-z0-9_]{1,64}$");

    for (size_t i = 0; i < opts->size(); ++i) {
        const std::string ptr = "/options/" + std::to_string(i);
        const json&       j   = (*opts)[i];
        if (!j.is_object()) {
            r.error(ptr, "must be an object");
            continue;
        }
        OptionDef o;
        o.id = r.string(j, "id", ptr, true);
        if (!o.id.empty() && !std::regex_match(o.id, id_re))
            r.error(ptr + "/id", "must match [a-z0-9_]{1,64}");
        if (!o.id.empty() && !ids.insert(o.id).second) r.error(ptr + "/id", "duplicate option id \"" + o.id + "\"");

        const std::string type = r.string(j, "type", ptr, true);
        if (auto t = option_type_from_string(type)) o.type = *t;
        else if (!type.empty()) r.error(ptr + "/type", "unknown option type \"" + type + "\"");

        o.label       = r.text(j, "label", ptr);
        o.description = r.text(j, "description", ptr);
        o.page        = r.string(j, "page", ptr, false, "general");
        o.required    = r.boolean(j, "required", ptr, false);
        o.modifiable  = r.boolean(j, "modifiable", ptr, true);
        o.pattern     = r.string(j, "pattern", ptr);
        o.path_kind   = r.string(j, "path_kind", ptr, false, "directory");
        o.create      = r.boolean(j, "create", ptr, false);
        o.min         = r.number(j, "min", ptr);
        o.max         = r.number(j, "max", ptr);
        if (auto v = r.number(j, "min_length", ptr)) o.min_length = static_cast<size_t>(*v);
        if (auto v = r.number(j, "max_length", ptr)) o.max_length = static_cast<size_t>(*v);
        o.when = read_when(r, j, ptr);

        if (o.path_kind != "directory" && o.path_kind != "file")
            r.error(ptr + "/path_kind", "must be \"directory\" or \"file\"");
        if (!o.pattern.empty()) {
            try {
                std::regex test(o.pattern);
            } catch (const std::regex_error&) {
                r.error(ptr + "/pattern", "invalid regular expression");
            }
        }

        if (const json* choices = r.array(j, "choices", ptr)) {
            for (size_t c = 0; c < choices->size(); ++c) {
                const std::string cptr = ptr + "/choices/" + std::to_string(c);
                const json&       cj   = (*choices)[c];
                OptionChoice      choice;
                if (cj.is_string()) {
                    choice.value = cj.get<std::string>();
                } else if (cj.is_object()) {
                    choice.value = r.string(cj, "value", cptr, true);
                    choice.label = r.text(cj, "label", cptr);
                } else {
                    r.error(cptr, "must be a string or { value, label }");
                    continue;
                }
                o.choices.push_back(std::move(choice));
            }
        }
        if ((o.type == OptionType::Choice || o.type == OptionType::MultiChoice) && o.choices.empty())
            r.error(ptr + "/choices", "choice options need at least one choice");

        if (const json* d = r.member(j, "default", ptr, true)) {
            o.default_value = *d;
            if (!default_matches_type(o))
                r.error(ptr + "/default", "default value does not match type \"" + std::string(to_string(o.type)) + "\"");
        }
        m.options.push_back(std::move(o));
    }
}

void add_builtin_options(Manifest& m)
{
    struct Builtin {
        const char* id;
        bool        value;
        const char* en;
        const char* fr;
    };
    static const Builtin builtins[] = {
        {"desktop_shortcut", true, "Create a desktop shortcut", "Créer un raccourci sur le Bureau"},
        {"add_to_path", false, "Add to PATH", "Ajouter au PATH"},
        {"associate_files", true, "Associate file types", "Associer les types de fichiers"},
    };

    std::set<std::string> referenced;
    for (const auto& s : m.shortcuts) collect_condition_options(s.when, referenced);
    for (const auto& o : m.options) collect_condition_options(o.when, referenced);
    for (const auto& f : m.file_associations) collect_condition_options(f.when, referenced);
    for (const auto& u : m.url_protocols) collect_condition_options(u.when, referenced);
    for (const auto& p : m.path_env) collect_condition_options(p.when, referenced);
    for (const auto& g : m.registry) collect_condition_options(g.when, referenced);
    for (const auto& p : m.prerequisites) collect_condition_options(p.when, referenced);

    for (const auto& b : builtins) {
        if (!referenced.count(b.id) || m.find_option(b.id)) continue;
        OptionDef o;
        o.id                 = b.id;
        o.type               = OptionType::Bool;
        o.default_value      = b.value;
        o.label.values["en"] = b.en;
        o.label.values["fr"] = b.fr;
        o.builtin            = true;
        m.options.push_back(std::move(o));
    }
}

void check_condition_references(Reader& r, const Manifest& m)
{
    const auto check = [&](const json& when, const std::string& ptr) {
        std::set<std::string> refs;
        collect_condition_options(when, refs);
        for (const auto& id : refs)
            if (!m.find_option(id)) r.error(ptr, "condition references unknown option \"" + id + "\"");
    };
    for (size_t i = 0; i < m.shortcuts.size(); ++i)
        check(m.shortcuts[i].when, "/integration/shortcuts/" + std::to_string(i));
    for (size_t i = 0; i < m.options.size(); ++i)
        check(m.options[i].when, "/options/" + std::to_string(i));
    for (size_t i = 0; i < m.file_associations.size(); ++i)
        check(m.file_associations[i].when, "/integration/file_associations/" + std::to_string(i));
    for (size_t i = 0; i < m.url_protocols.size(); ++i)
        check(m.url_protocols[i].when, "/integration/url_protocols/" + std::to_string(i));
    for (size_t i = 0; i < m.path_env.size(); ++i) check(m.path_env[i].when, "/integration/path_env");
    for (size_t i = 0; i < m.registry.size(); ++i)
        check(m.registry[i].when, "/integration/registry/" + std::to_string(i));
    for (size_t i = 0; i < m.prerequisites.size(); ++i)
        check(m.prerequisites[i].when, "/prerequisites/" + std::to_string(i));
    for (size_t i = 0; i < m.options.size(); ++i)
        if (!m.options[i].builtin && !m.option_pages.empty() && !m.find_page(m.options[i].page) &&
            m.options[i].page != "general")
            r.error("/options/" + std::to_string(i) + "/page", "unknown page \"" + m.options[i].page + "\"");
}

const std::regex& glob_re()
{
    static const std::regex re(R"(^[^\\:<>"|]+$)");
    return re;
}

void parse_globs(Reader& r, const json& obj, const std::string& key, const std::string& ptr,
                 std::vector<std::string>& out)
{
    out = r.strings(obj, key, ptr);
    for (const auto& g : out)
        if (g.empty() || g.front() == '/' || !std::regex_match(g, glob_re()))
            r.error(ptr + "/" + key, "invalid pattern \"" + g + "\" (relative, forward slashes, * ** ?)");
}

void parse_components(Reader& r, const json& doc, Manifest& m)
{
    const json* list = r.array(doc, "components", "");
    if (!list) return;
    std::set<std::string> ids;
    for (size_t i = 0; i < list->size(); ++i) {
        const std::string ptr = "/components/" + std::to_string(i);
        const json&       j   = (*list)[i];
        ComponentDef      c;
        c.id = r.string(j, "id", ptr, true);
        if (!c.id.empty() && !ids.insert(c.id).second) r.error(ptr + "/id", "duplicate component id \"" + c.id + "\"");
        c.label            = r.text(j, "label", ptr);
        c.description      = r.text(j, "description", ptr);
        c.required         = r.boolean(j, "required", ptr, false);
        c.default_selected = r.boolean(j, "default", ptr, true);
        parse_globs(r, j, "files", ptr, c.files);
        if (c.files.empty()) r.error(ptr + "/files", "a component needs at least one file pattern");
        m.components.push_back(std::move(c));
    }
}

void parse_option_pages(Reader& r, const json& doc, Manifest& m)
{
    const json* list = r.array(doc, "option_pages", "");
    if (!list) return;
    for (size_t i = 0; i < list->size(); ++i) {
        const std::string ptr = "/option_pages/" + std::to_string(i);
        OptionPage        p;
        p.id          = r.string((*list)[i], "id", ptr, true);
        p.title       = r.text((*list)[i], "title", ptr);
        p.description = r.text((*list)[i], "description", ptr);
        p.collapsed   = r.boolean((*list)[i], "collapsed", ptr, false);
        m.option_pages.push_back(std::move(p));
    }
}

HookDef parse_hook(Reader& r, const json& j, const std::string& ptr, const std::string& default_failure)
{
    HookDef h;
    h.run        = r.string(j, "run", ptr, true);
    h.args       = r.strings(j, "args", ptr);
    h.timeout_s  = r.integer(j, "timeout_s", ptr, 60);
    h.on_failure = r.string(j, "on_failure", ptr, false, default_failure);
    h.elevated   = r.boolean(j, "elevated", ptr, false);
    h.hidden     = r.boolean(j, "hidden", ptr, true);
    if (h.timeout_s <= 0) r.error(ptr + "/timeout_s", "must be > 0");
    if (h.on_failure != "rollback" && h.on_failure != "warn" && h.on_failure != "ignore" && h.on_failure != "abort")
        r.error(ptr + "/on_failure", "must be rollback, warn or ignore");
    if (h.on_failure == "abort") h.on_failure = "rollback";
    return h;
}

void parse_hooks(Reader& r, const json& doc, Manifest& m)
{
    const json* hooks = r.object(doc, "hooks", "");
    if (!hooks) return;
    for (const auto& [name, j] : hooks->items()) {
        const std::string ptr = "/hooks/" + name;
        if (std::find(std::begin(kHookNames), std::end(kHookNames), name) == std::end(kHookNames)) {
            r.error(ptr, "unknown hook (expected one of pre_install, post_install, pre_update, post_update, "
                         "post_repair, post_modify, pre_uninstall, post_uninstall)");
            continue;
        }
        if (!j.is_object()) {
            r.error(ptr, "must be an object");
            continue;
        }
        m.hooks[name] = parse_hook(r, j, ptr, "rollback");
    }
}

void parse_legacy(Reader& r, const json& doc, Manifest& m)
{
    const json* legacy = r.object(doc, "legacy", "");
    if (!legacy) return;
    r.unknown_keys(*legacy, "/legacy", {"detect", "actions"});

    if (const json* detect = r.array(*legacy, "detect", "/legacy")) {
        for (size_t i = 0; i < detect->size(); ++i) {
            const std::string ptr = "/legacy/detect/" + std::to_string(i);
            const json&       j   = (*detect)[i];
            LegacyDetect      d;
            d.type = r.string(j, "type", ptr, true);
            d.key  = r.string(j, "key", ptr);
            d.name = r.string(j, "name", ptr);
            d.path = r.string(j, "path", ptr);
            if (j.is_object() && j.contains("equals")) d.equals = j["equals"];
            if (d.type == "registry_key" || d.type == "registry_value") {
                if (d.key.empty()) r.error(ptr + "/key", "required for " + d.type);
                if (d.type == "registry_value" && d.name.empty()) r.error(ptr + "/name", "required for registry_value");
            } else if (d.type == "path") {
                if (d.path.empty()) r.error(ptr + "/path", "required for path");
            } else if (!d.type.empty()) {
                r.error(ptr + "/type", "must be registry_key, registry_value or path");
            }
            m.legacy.detect.push_back(std::move(d));
        }
    }

    if (const json* actions = r.array(*legacy, "actions", "/legacy")) {
        for (size_t i = 0; i < actions->size(); ++i) {
            const std::string ptr = "/legacy/actions/" + std::to_string(i);
            const json&       j   = (*actions)[i];
            LegacyAction      a;
            a.type          = r.string(j, "type", ptr, true);
            a.from_registry = r.string(j, "from_registry", ptr);
            a.path          = r.string(j, "path", ptr);
            a.args          = r.strings(j, "args", ptr);
            a.timeout_s     = r.integer(j, "timeout_s", ptr, 120);
            a.from          = r.string(j, "from", ptr);
            a.to            = r.string(j, "to", ptr);
            a.mode          = r.string(j, "mode", ptr, false, "move_if_target_empty");
            a.key           = r.string(j, "key", ptr);
            a.run           = r.string(j, "run", ptr);
            a.elevated      = r.boolean(j, "elevated", ptr, false);
            a.on_failure    = r.string(j, "on_failure", ptr, false, "warn");

            const auto need = [&](const std::string& value, const char* field) {
                if (value.empty()) r.error(ptr + "/" + field, std::string("required for ") + a.type);
            };
            if (a.type == "run_uninstaller") {
                if (a.from_registry.empty() && a.path.empty())
                    r.error(ptr, "run_uninstaller needs \"from_registry\" or \"path\"");
            } else if (a.type == "migrate") {
                need(a.from, "from");
                need(a.to, "to");
                if (a.mode != "move_if_target_empty" && a.mode != "merge_keep_target" && a.mode != "merge_overwrite")
                    r.error(ptr + "/mode", "must be move_if_target_empty, merge_keep_target or merge_overwrite");
            } else if (a.type == "delete_path" || a.type == "delete_shortcut") {
                need(a.path, "path");
            } else if (a.type == "delete_registry") {
                need(a.key, "key");
            } else if (a.type == "hook") {
                need(a.run, "run");
            } else if (!a.type.empty()) {
                r.error(ptr + "/type", "unknown legacy action \"" + a.type + "\"");
            }
            if (a.on_failure != "warn" && a.on_failure != "abort") r.error(ptr + "/on_failure", "must be warn or abort");
            m.legacy.actions.push_back(std::move(a));
        }
    }
    if (!m.legacy.actions.empty() && m.legacy.detect.empty())
        r.error("/legacy/detect", "legacy actions need at least one detection rule");
}

void parse_prerequisites(Reader& r, const json& doc, Manifest& m)
{
    const json* list = r.array(doc, "prerequisites", "");
    if (!list) return;
    std::set<std::string> ids;
    for (size_t i = 0; i < list->size(); ++i) {
        const std::string ptr = "/prerequisites/" + std::to_string(i);
        const json&       j   = (*list)[i];
        if (!j.is_object()) {
            r.error(ptr, "must be an object");
            continue;
        }
        r.unknown_keys(j, ptr, {"id", "min_version", "arch", "required", "reason", "when", "definition"});
        PrereqRequirement p;
        p.id          = r.string(j, "id", ptr, true);
        p.min_version = r.string(j, "min_version", ptr);
        p.arch        = r.string(j, "arch", ptr);
        p.required    = r.boolean(j, "required", ptr, true);
        p.reason      = r.text(j, "reason", ptr);
        p.when        = read_when(r, j, ptr);
        if (const json* d = r.object(j, "definition", ptr)) p.definition = *d;

        if (!p.id.empty() && !ids.insert(p.id).second) r.error(ptr + "/id", "duplicate prerequisite \"" + p.id + "\"");
        if (!p.arch.empty() && p.arch != "x64" && p.arch != "x86" && p.arch != "arm64")
            r.error(ptr + "/arch", "must be x64, x86 or arm64");
        if (!p.min_version.empty() && !is_loose_version(p.min_version))
            r.error(ptr + "/min_version", "must be a version like 14.40 or 8.0.1");
        if (p.definition.is_null()) {
            if (!p.id.empty() && !find_catalog_prereq(p.id))
                r.error(ptr + "/id", "unknown prerequisite \"" + p.id + "\" (not in the catalog, and no \"definition\")");
        } else {
            std::vector<std::string> errors;
            json def = p.definition;
            if (!def.contains("id")) def["id"] = p.id;
            parse_prereq_definition(def, errors);
            for (const auto& e : errors) r.error(ptr + "/definition", e);
        }
        m.prerequisites.push_back(std::move(p));
    }
}

void parse_integration_extras(Reader& r, const json& integ, Manifest& m)
{
    if (const json* list = r.array(integ, "file_associations", "/integration")) {
        static const std::regex ext_re(R"(^\.[A-Za-z0-9_\-]{1,32}$)");
        static const std::regex progid_re(R"(^[A-Za-z][A-Za-z0-9_.]{0,38}$)");
        for (size_t i = 0; i < list->size(); ++i) {
            const std::string  ptr = "/integration/file_associations/" + std::to_string(i);
            const json&        j   = (*list)[i];
            FileAssociationDef f;
            f.extension   = r.string(j, "extension", ptr, true);
            f.prog_id     = r.string(j, "prog_id", ptr, true);
            f.description = r.string(j, "description", ptr);
            f.icon        = r.string(j, "icon", ptr);
            f.command     = r.string(j, "command", ptr, true);
            f.when        = read_when(r, j, ptr, "associate_files");
            if (!f.extension.empty() && !std::regex_match(f.extension, ext_re))
                r.error(ptr + "/extension", "must look like \".ext\"");
            if (!f.prog_id.empty() && !std::regex_match(f.prog_id, progid_re))
                r.error(ptr + "/prog_id", "must be letters, digits, '.' or '_' (max 39)");
            m.file_associations.push_back(std::move(f));
        }
    }
    if (const json* list = r.array(integ, "url_protocols", "/integration")) {
        static const std::regex scheme_re(R"(^[a-z][a-z0-9+.\-]{1,31}$)");
        for (size_t i = 0; i < list->size(); ++i) {
            const std::string ptr = "/integration/url_protocols/" + std::to_string(i);
            const json&       j   = (*list)[i];
            UrlProtocolDef    u;
            u.scheme      = r.string(j, "scheme", ptr, true);
            u.command     = r.string(j, "command", ptr, true);
            u.description = r.string(j, "description", ptr);
            u.when        = read_when(r, j, ptr);
            if (!u.scheme.empty() && !std::regex_match(u.scheme, scheme_re))
                r.error(ptr + "/scheme", "must be a lowercase URL scheme");
            static const std::set<std::string> reserved = {"http", "https", "file", "ftp", "mailto", "ms-settings"};
            if (reserved.count(u.scheme)) r.error(ptr + "/scheme", "this scheme cannot be taken over");
            m.url_protocols.push_back(std::move(u));
        }
    }
    if (const json* pe = r.member(integ, "path_env", "/integration", false)) {
        // An object { dirs, option } or an array of such objects.
        const json list = pe->is_array() ? *pe : json::array({*pe});
        for (size_t i = 0; i < list.size(); ++i) {
            const std::string ptr = "/integration/path_env";
            if (!list[i].is_object()) {
                r.error(ptr, "must be { \"dirs\": [...] }");
                continue;
            }
            PathEnvDef p;
            p.dirs = r.strings(list[i], "dirs", ptr);
            p.when = read_when(r, list[i], ptr, "add_to_path");
            if (p.dirs.empty()) r.error(ptr + "/dirs", "at least one folder is required");
            m.path_env.push_back(std::move(p));
        }
    }
    if (const json* list = r.array(integ, "registry", "/integration")) {
        for (size_t i = 0; i < list->size(); ++i) {
            const std::string ptr = "/integration/registry/" + std::to_string(i);
            const json&       j   = (*list)[i];
            RegistryDef       g;
            g.key = r.string(j, "key", ptr, true);
            if (const json* v = r.object(j, "values", ptr)) {
                g.values = *v;
                for (const auto& [name, value] : v->items())
                    if (!value.is_string() && !value.is_number_integer())
                        r.error(ptr + "/values/" + name, "must be a string or an integer");
            } else {
                g.values = json::object();
            }
            g.when = read_when(r, j, ptr);
            if (g.key.find('\\') != std::string::npos) r.error(ptr + "/key", "use forward slashes");
            if (iequals(g.key.substr(0, 9), "Software/") == false)
                r.error(ptr + "/key", "must be below Software/");
            m.registry.push_back(std::move(g));
        }
    }
}

} // namespace

const PlatformSection& Manifest::target() const
{
#ifdef _WIN32
    return windows;
#else
    return linux_platform;
#endif
}

const PlatformSection* Manifest::section(std::string_view os) const
{
    const PlatformSection* s = os == "win" ? &windows : os == "linux" ? &linux_platform : nullptr;
    return s && s->declared ? s : nullptr;
}

ManifestLoadResult parse_manifest(const json& doc)
{
    Reader   r;
    Manifest m;
    m.raw = doc;

    if (!doc.is_object()) {
        r.error("", "manifest must be a JSON object");
        return {std::nullopt, r.diags};
    }

    r.unknown_keys(doc, "", {"$schema", "schema_version", "app", "source", "platforms", "install", "paths", "files",
                             "components", "options", "option_pages", "prerequisites", "integration", "processes",
                               "hooks", "legacy", "update", "signing", "portable", "linux_packages"});

    // schema_version
    if (const json* sv = r.member(doc, "schema_version", "", true)) {
        if (!sv->is_number_integer()) r.error("/schema_version", "must be an integer");
        else {
            m.schema_version = sv->get<int>();
            if (m.schema_version > kManifestSchemaVersion)
                r.error("/schema_version", "schema version " + std::to_string(m.schema_version) +
                                               " is newer than this engine supports (" +
                                               std::to_string(kManifestSchemaVersion) + ")");
            else if (m.schema_version < 1)
                r.error("/schema_version", "must be >= 1");
        }
    }

    // app
    if (const json* app = r.object(doc, "app", "", true)) {
        r.unknown_keys(*app, "/app", {"id", "name", "file_name", "publisher", "description", "homepage", "icon",
                                      "banner", "license"});
        m.app.id = r.string(*app, "id", "/app", true);
        if (!m.app.id.empty() && !is_valid_app_id(m.app.id))
            r.error("/app/id", "must be \"<publisher>.<name>\" with 3-64 characters in [a-z0-9.-]");
        m.app.name      = r.string(*app, "name", "/app", true);
        m.app.publisher = r.string(*app, "publisher", "/app", true);
        m.app.file_name = r.string(*app, "file_name", "/app");
        if (m.app.file_name.empty()) {
            m.app.file_name = m.app.name;
            m.app.file_name.erase(std::remove(m.app.file_name.begin(), m.app.file_name.end(), ' '),
                                  m.app.file_name.end());
        }
        for (const auto* field : {&m.app.name, &m.app.publisher, &m.app.file_name}) {
            if (field->find_first_of("\\/:*?\"<>|") != std::string::npos)
                r.error("/app", "name, publisher and file_name must be valid in file names");
        }
        m.app.description = r.text(*app, "description", "/app");
        m.app.homepage    = r.string(*app, "homepage", "/app");
        m.app.icon        = r.string(*app, "icon", "/app");
        m.app.banner      = r.string(*app, "banner", "/app");
        m.app.license     = r.string(*app, "license", "/app");
    }

    // source
    if (const json* src = r.object(doc, "source", "", true)) {
        m.github = r.string(*src, "github", "/source", true);
        static const std::regex repo_re("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$");
        if (!m.github.empty() && !std::regex_match(m.github, repo_re))
            r.error("/source/github", "must be \"owner/repo\"");
    }
    if (m.app.homepage.empty() && !m.github.empty()) m.app.homepage = "https://github.com/" + m.github;

    // platforms
    if (const json* platforms = r.object(doc, "platforms", "", true)) {
        r.unknown_keys(*platforms, "/platforms", {"windows", "linux"});
        for (auto [name, section] : {std::pair{"windows", &m.windows}, std::pair{"linux", &m.linux_platform}}) {
            const std::string ptr = std::string("/platforms/") + name;
            const json*       j   = r.object(*platforms, name, "/platforms");
            if (!j) continue;
            section->declared = true;
            r.unknown_keys(*j, ptr, {"archs", "min_os", "main_executable"});
            if (j->contains("archs")) section->archs = r.strings(*j, "archs", ptr);
            section->min_os          = r.string(*j, "min_os", ptr);
            section->main_executable = r.string(*j, "main_executable", ptr, true);
            for (const auto& a : section->archs)
                if (a != "x64" && a != "arm64" && (a != "x86" || section == &m.linux_platform))
                    r.error(ptr + "/archs", "unknown architecture \"" + a + "\"");
        }
        if (!m.windows.declared && !m.linux_platform.declared)
            r.error("/platforms", "at least one of \"windows\" and \"linux\" is required");
    }

    // install
    m.install.default_dir[Scope::User]    = "{programs}/{app.name}";
    m.install.default_dir[Scope::Machine] = "{programfiles}/{app.name}";
    if (const json* inst = r.object(doc, "install", "")) {
        r.unknown_keys(*inst, "/install",
                       {"scopes", "default_scope", "default_dir", "allow_custom_dir", "launch_after_install"});
        if (inst->contains("scopes")) {
            m.install.scopes.clear();
            for (const auto& s : r.strings(*inst, "scopes", "/install")) {
                if (auto sc = scope_from_string(s)) m.install.scopes.push_back(*sc);
                else r.error("/install/scopes", "unknown scope \"" + s + "\"");
            }
            if (m.install.scopes.empty()) r.error("/install/scopes", "at least one scope is required");
        }
        m.install.default_scope = m.install.scopes.empty() ? Scope::User : m.install.scopes.front();
        if (const std::string ds = r.string(*inst, "default_scope", "/install"); !ds.empty()) {
            if (auto sc = scope_from_string(ds)) {
                m.install.default_scope = *sc;
                if (std::find(m.install.scopes.begin(), m.install.scopes.end(), *sc) == m.install.scopes.end())
                    r.error("/install/default_scope", "default scope is not listed in \"scopes\"");
            } else {
                r.error("/install/default_scope", "unknown scope \"" + ds + "\"");
            }
        }
        if (const json* dd = r.member(*inst, "default_dir", "/install", false)) {
            if (dd->is_string()) {
                m.install.default_dir[Scope::User] = m.install.default_dir[Scope::Machine] = dd->get<std::string>();
            } else if (dd->is_object()) {
                for (const auto& [k, v] : dd->items()) {
                    auto sc = scope_from_string(k);
                    if (!sc || !v.is_string()) r.error("/install/default_dir/" + k, "expected \"user\" or \"machine\" path");
                    else m.install.default_dir[*sc] = v.get<std::string>();
                }
            } else {
                r.error("/install/default_dir", "must be a path or { \"user\": ..., \"machine\": ... }");
            }
        }
        m.install.allow_custom_dir     = r.boolean(*inst, "allow_custom_dir", "/install", true);
        m.install.launch_after_install = r.boolean(*inst, "launch_after_install", "/install", true);
    }

    // paths
#ifdef _WIN32
    m.paths.config = "{appdata}/{app.publisher}/{app.name}";
    m.paths.data   = "{localappdata}/{app.publisher}/{app.name}/data";
    m.paths.cache  = "{localappdata}/{app.publisher}/{app.name}/cache";
    m.paths.logs   = "{localappdata}/{app.publisher}/{app.name}/logs";
#else   // XDG: ~/.config, ~/.local/share, ~/.cache, ~/.local/state
    m.paths.config = "{appdata}/{app.publisher}/{app.name}";
    m.paths.data   = "{localappdata}/{app.publisher}/{app.name}";
    m.paths.cache  = "{cache_home}/{app.publisher}/{app.name}";
    m.paths.logs   = "{state_home}/{app.publisher}/{app.name}/logs";
#endif
    if (const json* paths = r.object(doc, "paths", "")) {
        r.unknown_keys(*paths, "/paths", {"config", "data", "cache", "logs", "extra"});
        m.paths.config = r.string(*paths, "config", "/paths", false, m.paths.config);
        m.paths.data   = r.string(*paths, "data", "/paths", false, m.paths.data);
        m.paths.cache  = r.string(*paths, "cache", "/paths", false, m.paths.cache);
        m.paths.logs   = r.string(*paths, "logs", "/paths", false, m.paths.logs);
        if (const json* extra = r.array(*paths, "extra", "/paths")) {
            for (size_t i = 0; i < extra->size(); ++i) {
                const std::string ptr = "/paths/extra/" + std::to_string(i);
                ExtraPath         e;
                e.path              = r.string((*extra)[i], "path", ptr, true);
                const std::string c = r.string((*extra)[i], "category", ptr, true);
                if (auto cat = path_category_from_string(c); cat && *cat != PathCategory::Install) e.category = *cat;
                else if (!c.empty()) r.error(ptr + "/category", "must be config, data, cache, logs or user_files");
                m.paths.extra.push_back(std::move(e));
            }
        }
    }

    // files
    if (const json* files = r.object(doc, "files", "")) {
        r.unknown_keys(*files, "/files", {"mutable", "exclude"});
        parse_globs(r, *files, "mutable", "/files", m.mutable_files);
        parse_globs(r, *files, "exclude", "/files", m.exclude_files);
    }

    parse_components(r, doc, m);
    parse_options(r, doc, m);
    parse_option_pages(r, doc, m);

    // integration
    if (const json* integ = r.object(doc, "integration", "")) {
        r.unknown_keys(*integ, "/integration",
                       {"shortcuts", "file_associations", "url_protocols", "path_env", "registry"});
        if (const json* shortcuts = r.array(*integ, "shortcuts", "/integration")) {
            for (size_t i = 0; i < shortcuts->size(); ++i) {
                const std::string ptr = "/integration/shortcuts/" + std::to_string(i);
                const json&       j   = (*shortcuts)[i];
                ShortcutDef       s;
                const std::string loc = r.string(j, "location", ptr, true);
                if (auto l = shortcut_location_from_string(loc)) s.location = *l;
                else if (!loc.empty()) r.error(ptr + "/location", "must be start_menu, desktop or startup");
                s.name        = r.string(j, "name", ptr, true);
                s.target      = r.string(j, "target", ptr, true);
                s.args        = r.string(j, "args", ptr);
                s.icon        = r.string(j, "icon", ptr);
                s.working_dir = r.string(j, "working_dir", ptr);
                s.description = r.string(j, "description", ptr);
                s.when        = read_when(r, j, ptr);
                m.shortcuts.push_back(std::move(s));
            }
        }
        parse_integration_extras(r, *integ, m);
    }

    // processes
    if (const json* proc = r.object(doc, "processes", "")) {
        r.unknown_keys(*proc, "/processes", {"close_strategy", "graceful_timeout_s", "extra_names"});
        m.processes.close_strategy = r.string(*proc, "close_strategy", "/processes", false, "ask");
        if (m.processes.close_strategy != "ask" && m.processes.close_strategy != "graceful" &&
            m.processes.close_strategy != "force")
            r.error("/processes/close_strategy", "must be ask, graceful or force");
        m.processes.graceful_timeout_s = r.integer(*proc, "graceful_timeout_s", "/processes", 10);
        m.processes.extra_names        = r.strings(*proc, "extra_names", "/processes");
    }

    // update
    if (const json* upd = r.object(doc, "update", "")) {
        r.unknown_keys(*upd, "/update", {"channels", "default_channel", "check_interval_hours", "auto_download",
                                              "confirm_startup", "confirm_attempts"});
        if (upd->contains("channels")) m.update.channels = r.strings(*upd, "channels", "/update");
        m.update.default_channel      = r.string(*upd, "default_channel", "/update", false, "stable");
        m.update.check_interval_hours = r.integer(*upd, "check_interval_hours", "/update", 24);
        m.update.auto_download        = r.boolean(*upd, "auto_download", "/update", true);
        m.update.confirm_startup      = r.boolean(*upd, "confirm_startup", "/update", false);
        m.update.confirm_attempts     = r.integer(*upd, "confirm_attempts", "/update", 3);
        if (m.update.confirm_attempts < 1 || m.update.confirm_attempts > 20)
            r.error("/update/confirm_attempts", "must be between 1 and 20");
        for (const auto& c : m.update.channels)
            if (c != "stable" && c != "beta") r.error("/update/channels", "unknown channel \"" + c + "\"");
    }

    if (const json* packages = r.object(doc, "linux_packages", "")) {
        r.unknown_keys(*packages, "/linux_packages", {"run", "deb"});
        m.linux_packages.run = r.boolean(*packages, "run", "/linux_packages", true);
        if (const json* deb = r.object(*packages, "deb", "/linux_packages")) {
            const std::string ptr = "/linux_packages/deb";
            r.unknown_keys(*deb, ptr, {"enabled", "package", "maintainer", "depends", "section", "apt"});
            auto& d = m.linux_packages.deb;
            d.enabled = r.boolean(*deb, "enabled", ptr, false);
            d.package = r.string(*deb, "package", ptr, false, m.app.id);
            d.maintainer = r.string(*deb, "maintainer", ptr, d.enabled);
            d.depends = r.string(*deb, "depends", ptr, false);
            d.section = r.string(*deb, "section", ptr, false, "utils");
            if (d.enabled && !m.linux_platform.declared) r.error(ptr, "declare platforms.linux before enabling Debian output");
            if (d.enabled && !valid_debian_package_name(d.package)) r.error(ptr + "/package", "invalid Debian package name (lowercase letters, digits, + . -; at least two characters)");
            for (const auto& field : {"maintainer", "depends", "section"}) {
                const auto value = deb->value(field, json());
                if (value.is_string() && value.get<std::string>().find_first_of("\r\n\0", 0, 3) != std::string::npos)
                    r.error(ptr + "/" + field, "must be a single control-field line");
            }
            if (d.enabled && d.section.empty()) r.error(ptr + "/section", "provide a nonempty Debian section");
            if (d.enabled && d.maintainer.empty()) r.error(ptr + "/maintainer", "provide the Debian package maintainer");
            if (const json* apt = r.object(*deb, "apt", ptr)) {
                const auto ap = ptr + "/apt";
                r.unknown_keys(*apt, ap, {"enabled", "uri", "suite", "components", "key_file"});
                d.apt.enabled = r.boolean(*apt, "enabled", ap, false);
                d.apt.uri = r.string(*apt, "uri", ap, d.apt.enabled);
                d.apt.suite = r.string(*apt, "suite", ap, false, "stable");
                if (apt->contains("components")) d.apt.components = r.strings(*apt, "components", ap);
                d.apt.key_file = r.string(*apt, "key_file", ap, d.apt.enabled);
                if ((d.apt.enabled || !d.apt.uri.empty()) && (!d.apt.uri.starts_with("https://") || d.apt.uri.size() <= 8 || d.apt.uri.find_first_of(" \t\r\n@?#") != std::string::npos))
                    r.error(ap + "/uri", "use an HTTPS repository URI without credentials, whitespace, query or fragment");
                if ((d.apt.enabled || !d.apt.key_file.empty()) && !is_safe_archive_path(d.apt.key_file))
                    r.error(ap + "/key_file", "use a relative OpenPGP public-key file inside the manifest folder");
                if (d.apt.enabled) {
                    if (!d.enabled) r.error(ap, "APT repository configuration requires Debian output");
                    static const std::regex apt_word("^[A-Za-z0-9][A-Za-z0-9._/-]*$");
                    if (!std::regex_match(d.apt.suite, apt_word)) r.error(ap + "/suite", "invalid APT suite");
                    if (d.apt.components.empty()) r.error(ap + "/components", "provide at least one APT component");
                    for (const auto& component : d.apt.components)
                        if (!std::regex_match(component, apt_word) || component.find('/') != std::string::npos)
                            r.error(ap + "/components", "invalid APT component");
                }
            }
        }
    }

    if(const json* portable=r.object(doc,"portable","")) {
        r.unknown_keys(*portable,"/portable",{"windows","linux","config","data","cache","logs","preserve"});
        m.portable.windows=r.boolean(*portable,"windows","/portable",false);
        m.portable.linux_enabled=r.boolean(*portable,"linux","/portable",false);
        if(m.portable.windows&&!m.windows.declared)r.error("/portable/windows","declare platforms.windows before enabling its portable release");
        if(m.portable.linux_enabled&&!m.linux_platform.declared)r.error("/portable/linux","declare platforms.linux before enabling its portable release");
        for(auto [name,target]:{std::pair{"config",&m.portable.config},std::pair{"data",&m.portable.data},std::pair{"cache",&m.portable.cache},std::pair{"logs",&m.portable.logs}}) {
            *target=r.string(*portable,name,"/portable",false,*target);
            if(!valid_portable_path(*target))r.error(std::string("/portable/")+name,"must be a nonempty relative data folder outside _cyinstall and _hooks");
        }
        if(portable->contains("preserve"))m.portable.preserve=r.strings(*portable,"preserve","/portable");
        for(const auto& path:m.portable.preserve)if(!valid_portable_path(path))r.error("/portable/preserve","must contain relative data folders");
        std::vector<std::string> directories=m.portable.preserve;
        for(const auto& path:{m.portable.config,m.portable.data,m.portable.cache,m.portable.logs})directories.push_back(path);
        for(const auto* platform:{&m.windows,&m.linux_platform})if(platform->declared)
            for(const auto& dir:directories)if(to_lower_ascii(platform->main_executable)==to_lower_ascii(dir)||to_lower_ascii(platform->main_executable).starts_with(to_lower_ascii(dir)+"/"))
                r.error("/portable","the main executable cannot be inside a preserved data folder");
    }

    // signing
    if (const json* sign = r.object(doc, "signing", "", true)) {
        r.unknown_keys(*sign, "/signing", {"publisher_key", "authenticode_publisher"});
        m.signing.publisher_key = r.string(*sign, "publisher_key", "/signing", true);
        static const std::regex key_re("^ed25519:[A-Za-z0-9+/]{43}=$");
        if (!m.signing.publisher_key.empty() && !std::regex_match(m.signing.publisher_key, key_re))
            r.error("/signing/publisher_key", "must be \"ed25519:\" followed by a base64 32-byte public key");
        m.signing.authenticode_publisher = r.string(*sign, "authenticode_publisher", "/signing");
    }

    // Features described by the specification but implemented in later phases.
    parse_hooks(r, doc, m);
    parse_legacy(r, doc, m);

    parse_prerequisites(r, doc, m);

    add_builtin_options(m);
    check_condition_references(r, m);

    if (r.has_errors()) return {std::nullopt, r.diags};
    return {std::move(m), r.diags};
}

ManifestLoadResult load_manifest_file(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) return {std::nullopt, {{Diagnostic::Severity::Error, "", "cannot open " + path_to_utf8(file)}}};
    try {
        return parse_manifest(json::parse(in));
    } catch (const json::parse_error& e) {
        return {std::nullopt, {{Diagnostic::Severity::Error, "", std::string("invalid JSON: ") + e.what()}}};
    }
}

} // namespace cyi
