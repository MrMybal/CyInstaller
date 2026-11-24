#include "cyi/fs_safety.hpp"

#include "cyi/text.hpp"
#include "win_util.hpp"

#include <algorithm>

namespace cyi {
namespace {

size_t depth_below(const fs::path& child, const fs::path& parent)
{
    const fs::path rel = normalize_path(child).lexically_relative(normalize_path(parent));
    size_t         n   = 0;
    for (const auto& part : rel)
        if (!part.empty() && part != ".") ++n;
    return n;
}

// A path component that contains the application name ("MonApp", "MonApp Old", "mrmybal.monapp").
bool contains_app_segment(const fs::path& p, const AppIdentity& app)
{
    for (const auto& part : p) {
        const std::string seg = to_lower_ascii(narrow(part.wstring()));
        for (const auto* name : {&app.id, &app.name, &app.file_name}) {
            if (name->size() >= 3 && seg.find(to_lower_ascii(*name)) != std::string::npos) return true;
        }
    }
    return false;
}

fs::path resolve_links(const fs::path& p)
{
    std::error_code ec;
    fs::path        resolved = fs::weakly_canonical(p, ec);
    return normalize_path(ec ? p : resolved);
}

bool is_reparse_point(const fs::path& p)
{
    const DWORD attrs = GetFileAttributesW(p.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

void clear_readonly(const fs::path& p)
{
    const DWORD attrs = GetFileAttributesW(p.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(p.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
}

void remove_entry(const fs::path& p, std::vector<std::string>& errors)
{
    const DWORD attrs = GetFileAttributesW(p.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return;   // already gone
    clear_readonly(p);

    const bool is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (is_dir && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
        // Real directory: recurse, never following links found inside.
        WIN32_FIND_DATAW fd;
        HANDLE           h = FindFirstFileExW((p / L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                              nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring_view name = fd.cFileName;
                if (name == L"." || name == L"..") continue;
                remove_entry(p / fd.cFileName, errors);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }

    // Directories (real or link) are removed with RemoveDirectory; a directory link is removed as a link.
    const BOOL ok = is_dir ? RemoveDirectoryW(p.c_str()) : DeleteFileW(p.c_str());
    if (!ok) errors.push_back(path_to_utf8(p) + ": " + win::format_error(GetLastError()));
}

} // namespace

DeleteDecision check_deletable(const fs::path& target, const ProtectedFolders& pf, const AppIdentity& app)
{
    if (target.empty() || !target.is_absolute()) return {false, "path is not absolute"};
    const std::wstring raw = target.wstring();
    if (raw.find(L'{') != std::wstring::npos || raw.find(L'}') != std::wstring::npos)
        return {false, "path contains an unresolved variable"};

    const fs::path p = resolve_links(target);
    if (path_equals(p, p.root_path())) return {false, "volume root"};

    for (const auto& sys : pf.system) {
        if (path_is_within(p, sys) || path_is_within(sys, p)) return {false, "system folder"};
    }
    for (const auto* list : {&pf.known, &pf.roots}) {
        for (const auto& k : *list) {
            if (path_is_within(k, p)) return {false, "protected folder or one of its parents (" + path_to_utf8(k) + ")"};
        }
    }

    // Find the deepest protected folder containing the target (the volume root counts as one).
    fs::path base   = p.root_path();
    size_t   depth  = depth_below(p, base);
    for (const auto* list : {&pf.known, &pf.roots}) {
        for (const auto& k : *list) {
            if (path_is_within(p, k)) {
                const size_t d = depth_below(p, k);
                if (d < depth) {
                    depth = d;
                    base  = k;
                }
            }
        }
    }
    if (depth < 2 && !contains_app_segment(p.lexically_relative(base), app))
        return {false, "too close to " + path_to_utf8(base) + " and not named after the application"};

    return {true, {}};
}

bool remove_tree(const fs::path& target, std::vector<std::string>& errors)
{
    remove_entry(target, errors);
    return GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES;
}

void remove_empty_dirs_upwards(const fs::path& dir, const fs::path& stop_at)
{
    fs::path current = normalize_path(dir);
    const fs::path stop = normalize_path(stop_at);
    while (!current.empty() && path_is_within(current, stop) && !path_equals(current, stop)) {
        if (is_reparse_point(current) || !RemoveDirectoryW(current.c_str())) break;   // not empty, or a link
        current = current.parent_path();
    }
}

} // namespace cyi
