#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

// Folders that must never be deleted themselves (docs/09-security.md §5).
struct ProtectedFolders {
    std::vector<fs::path> known;     // user profile, AppData, Documents... (subfolders may be deleted)
    std::vector<fs::path> system;    // Windows directory: nothing inside may be deleted
    std::vector<fs::path> roots;     // Program Files, ProgramData...: subfolders may be deleted
};

struct AppIdentity {
    std::string id;
    std::string name;
    std::string file_name;
};

struct DeleteDecision {
    bool        allowed = false;
    std::string reason;   // why it was refused
};

// Decides whether `target` may be deleted recursively by the engine.
DeleteDecision check_deletable(const fs::path& target, const ProtectedFolders& protected_folders,
                               const AppIdentity& app);

// Deletes a file or a directory tree. Symbolic links and junctions are deleted as links and never
// followed. Read-only attributes are cleared. Failures are appended to `errors`.
// Returns true if `target` no longer exists.
bool remove_tree(const fs::path& target, std::vector<std::string>& errors);

// Deletes `dir` and its empty parents, stopping at `stop_at` (exclusive) or at the first non-empty one.
void remove_empty_dirs_upwards(const fs::path& dir, const fs::path& stop_at);

} // namespace cyi
