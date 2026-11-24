#include "cyi/fs_util.hpp"

#include "win_util.hpp"

#include <fstream>
#include <random>
#include <sstream>

namespace cyi {

void write_text_atomic(const fs::path& file, const std::string& content)
{
    fs::create_directories(file.parent_path());
    fs::path tmp = file;
    tmp += L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(tmp));
        out << content;
        out.flush();
        if (!out) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(tmp));
    }
    if (!MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        win::throw_error("cannot replace " + path_to_utf8(file));
}

void write_json_atomic(const fs::path& file, const nlohmann::json& value)
{
    write_text_atomic(file, value.dump(2) + "\n");
}

nlohmann::json read_json_file(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) throw Error(ExitCode::Error, "cannot read " + path_to_utf8(file));
    try {
        return nlohmann::json::parse(in);
    } catch (const nlohmann::json::parse_error& e) {
        throw Error(ExitCode::InvalidManifest, "invalid JSON in " + path_to_utf8(file) + ": " + e.what());
    }
}

void move_path(const fs::path& from, const fs::path& to)
{
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH))
        win::throw_error("cannot move " + path_to_utf8(from) + " to " + path_to_utf8(to));
}

uint64_t free_disk_space(const fs::path& p)
{
    fs::path existing = p;
    while (!existing.empty() && GetFileAttributesW(existing.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (existing == existing.parent_path()) break;
        existing = existing.parent_path();
    }
    ULARGE_INTEGER available{};
    if (!GetDiskFreeSpaceExW(existing.c_str(), &available, nullptr, nullptr)) return UINT64_MAX;
    return available.QuadPart;
}

bool is_directory_empty(const fs::path& dir)
{
    std::error_code ec;
    return fs::is_empty(dir, ec) || ec;
}

fs::path create_unique_directory(const fs::path& parent, const std::wstring& prefix)
{
    std::random_device rd;
    fs::create_directories(parent);
    for (int attempt = 0; attempt < 100; ++attempt) {
        std::wstringstream name;
        name << prefix << std::hex << rd() << rd();
        const fs::path dir = parent / name.str();
        if (CreateDirectoryW(dir.c_str(), nullptr)) return dir;
        if (GetLastError() != ERROR_ALREADY_EXISTS) win::throw_error("cannot create " + path_to_utf8(dir));
    }
    throw Error(ExitCode::Error, "cannot create a unique directory in " + path_to_utf8(parent));
}

} // namespace cyi
