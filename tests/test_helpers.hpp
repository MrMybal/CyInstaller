#pragma once

#include <cyi/fs_safety.hpp>

#include <miniz.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test {

namespace fs = std::filesystem;

// A temporary folder deleted at the end of the test.
class TempDir {
public:
    TempDir()
    {
        std::random_device rd;
        path_ = fs::temp_directory_path() / (L"cyi-test-" + std::to_wstring(rd()) + std::to_wstring(rd()));
        fs::create_directories(path_);
    }
    ~TempDir()
    {
        std::vector<std::string> errors;
        cyi::remove_tree(path_, errors);
    }
    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

inline void write_file(const fs::path& p, const std::string& content)
{
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << content;
}

inline std::string read_file(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Builds a zip from (entry name, content) pairs. Entry names are written as given.
inline void make_zip(const fs::path& file, const std::vector<std::pair<std::string, std::string>>& entries)
{
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) throw std::runtime_error("zip init");
    for (const auto& [name, content] : entries)
        if (!mz_zip_writer_add_mem(&zip, name.c_str(), content.data(), content.size(), MZ_DEFAULT_LEVEL))
            throw std::runtime_error("zip add " + name);
    void*  buf  = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &buf, &size)) throw std::runtime_error("zip finalize");
    std::ofstream(file, std::ios::binary).write(static_cast<const char*>(buf), static_cast<std::streamsize>(size));
    mz_free(buf);
    mz_zip_writer_end(&zip);
}

} // namespace test
