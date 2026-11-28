#include "cyi/fs_util.hpp"

#include "cyi/error.hpp"
#include "cyi/platform.hpp"
#include "cyi/text.hpp"
#include "sys.hpp"

#include <atomic>
#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>

namespace cyi {

void write_text_atomic(const fs::path& file, const std::string& content)
{
    fs::create_directories(file.parent_path());
    // One temporary name per writer: two engines started together never write into the same file.
    static std::atomic<unsigned> counter{0};
    fs::path tmp = file;
    tmp += widen("." + std::to_string(current_process_id()) + "-" + std::to_string(++counter) + ".tmp");
    bool written = false;
    if (std::FILE* out = sys::open_file(tmp, "wb")) {
        written = content.empty() || std::fwrite(content.data(), 1, content.size(), out) == content.size();
        // The data reaches the disk before the rename: a power loss never leaves an empty or
        // half-written file under the final name.
        written = sys::sync_file(out) && written;
        written = std::fclose(out) == 0 && written;
    }
    const auto discard = [&] {
        std::string ignored;
        sys::delete_file(tmp, ignored);
    };
    if (!written) {
        discard();
        throw Error(ExitCode::Error, "cannot write " + path_to_utf8(tmp));
    }
    try {
        if (!sys::rename_path(tmp, file, true)) throw Error(ExitCode::Error, "cannot replace " + path_to_utf8(file));
    } catch (...) {
        discard();
        throw;
    }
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
    if (!sys::rename_path(from, to, false))
        throw Error(ExitCode::Error, "cannot move " + path_to_utf8(from) + " to " + path_to_utf8(to) + " (different volumes)");
}

uint64_t free_disk_space(const fs::path& p)
{
    return sys::free_space(p);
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
        if (sys::create_new_directory(dir)) return dir;
    }
    throw Error(ExitCode::Error, "cannot create a unique directory in " + path_to_utf8(parent));
}

} // namespace cyi
