#include "cyi/archive.hpp"

#include "cyi/error.hpp"
#include "cyi/sha256.hpp"
#include "cyi/text.hpp"
#include "sys.hpp"

#include <miniz.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>

namespace cyi {
namespace {

bool is_reserved_device_name(std::string_view segment)
{
    std::string base = to_lower_ascii(segment.substr(0, segment.find('.')));
    static const std::set<std::string> reserved = {
        "con",  "prn",  "aux",  "nul",  "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
        "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9", "conin$", "conout$"};
    return reserved.count(base) > 0;
}

std::string normalize_entry_name(std::string_view name)
{
    std::string s(name);
    for (auto& c : s)
        if (c == '\\') c = '/';
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

// RAII wrapper around a miniz reader opened from a wide path.
class ZipReader {
public:
    explicit ZipReader(const fs::path& file)
    {
        if (!(file_ = sys::open_file(file, "rb")))
            throw Error(ExitCode::Error, "cannot open archive " + path_to_utf8(file));
        if (!mz_zip_reader_init_cfile(&zip_, file_, 0, 0)) {
            std::fclose(file_);
            throw Error(ExitCode::IntegrityFailed, "invalid zip archive " + path_to_utf8(file));
        }
    }
    ~ZipReader()
    {
        mz_zip_reader_end(&zip_);
        if (file_) std::fclose(file_);
    }
    ZipReader(const ZipReader&)            = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    mz_zip_archive* get() { return &zip_; }

private:
    FILE*          file_ = nullptr;
    mz_zip_archive zip_{};
};

struct Entry {
    mz_uint      index;
    ArchiveEntry info;
    uint32_t     unix_mode = 0;   // permissions stored by a Unix zip tool (0 = none)
};

std::vector<Entry> validated_entries(mz_zip_archive* zip)
{
    std::vector<Entry>    entries;
    std::set<std::string> seen;   // lowercase paths, to detect case-insensitive duplicates
    const mz_uint         count = mz_zip_reader_get_num_files(zip);

    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(zip, i, &st))
            throw Error(ExitCode::IntegrityFailed, "cannot read zip entry #" + std::to_string(i));

        const std::string path = normalize_entry_name(st.m_filename);
        if (!is_safe_archive_path(path))
            throw Error(ExitCode::IntegrityFailed, "unsafe path in archive: \"" + std::string(st.m_filename) + "\"");
        if (st.m_is_encrypted || !st.m_is_supported)
            throw Error(ExitCode::IntegrityFailed, "unsupported or encrypted zip entry: " + path);

        const mz_uint16 made_by_os = static_cast<mz_uint16>(st.m_version_made_by >> 8);
        const mz_uint32 unix_mode  = st.m_external_attr >> 16;
        if (made_by_os == 3 /* Unix */ && (unix_mode & 0xF000) == 0xA000)
            throw Error(ExitCode::IntegrityFailed, "symbolic links are not allowed in archives: " + path);

        if (!seen.insert(to_lower_ascii(path)).second && !st.m_is_directory)
            throw Error(ExitCode::IntegrityFailed, "duplicate entry in archive: " + path);

        entries.push_back({i, {path, st.m_uncomp_size, st.m_is_directory != 0}, made_by_os == 3 ? unix_mode & 0777u : 0u});
    }
    return entries;
}

} // namespace

bool is_safe_archive_path(std::string_view path) noexcept
{
    if (path.empty() || path.size() > 1024) return false;
    if (path.front() == '/' || path.front() == '\\') return false;

    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find_first_of("/\\", start);
        if (end == std::string_view::npos) end = path.size();
        const std::string_view seg = path.substr(start, end - start);

        if (seg.empty() || seg == "." || seg == "..") return false;
        if (seg.back() == '.' || seg.back() == ' ') return false;
        for (unsigned char c : seg) {
            if (c < 0x20 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                return false;
        }
        if (is_reserved_device_name(seg)) return false;
        start = end + 1;
    }
    return true;
}

namespace {

uint32_t le32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t le16(const unsigned char* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

// miniz writes no Unix permissions: they are set afterwards in the central directory, whose fields
// have a fixed size (version made by = Unix, external attributes = mode << 16).
void set_unix_modes(const fs::path& zip, const std::map<std::string, uint32_t>& modes)
{
    std::fstream f(zip, std::ios::binary | std::ios::in | std::ios::out);
    if (!f) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(zip));
    f.seekg(0, std::ios::end);
    const uint64_t size = static_cast<uint64_t>(f.tellg());
    const uint64_t tail = std::min<uint64_t>(size, 22 + 65535);
    std::vector<unsigned char> end(tail);
    f.seekg(static_cast<std::streamoff>(size - tail));
    f.read(reinterpret_cast<char*>(end.data()), static_cast<std::streamsize>(tail));
    size_t eocd = std::string::npos;
    for (size_t i = tail >= 22 ? tail - 22 + 1 : 0; i-- > 0;)
        if (le32(&end[i]) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(zip));
    const uint32_t cd_size   = le32(&end[eocd + 12]);
    const uint32_t cd_offset = le32(&end[eocd + 16]);
    std::vector<unsigned char> cd(cd_size);
    f.seekg(cd_offset);
    f.read(reinterpret_cast<char*>(cd.data()), cd_size);
    for (size_t p = 0; p + 46 <= cd.size() && le32(&cd[p]) == 0x02014b50;) {
        const uint16_t name_len = le16(&cd[p + 28]), extra_len = le16(&cd[p + 30]), comment_len = le16(&cd[p + 32]);
        const std::string name(reinterpret_cast<const char*>(&cd[p + 46]), name_len);
        if (auto it = modes.find(name); it != modes.end()) {
            cd[p + 4] = 20;   // version made by: 2.0,
            cd[p + 5] = 3;    // on Unix
            const uint32_t attr = (it->second << 16) | (le32(&cd[p + 38]) & 0xFFFF);
            for (int k = 0; k < 4; ++k) cd[p + 38 + k] = static_cast<unsigned char>(attr >> (8 * k));
        }
        p += 46u + name_len + extra_len + comment_len;
    }
    f.seekp(cd_offset);
    f.write(reinterpret_cast<const char*>(cd.data()), cd_size);
    if (!f) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(zip));
}

} // namespace

void create_archive(const fs::path& zip, const std::vector<std::pair<std::string, fs::path>>& entries,
                    const std::set<std::string>& executables)
{
    fs::create_directories(fs::absolute(zip).parent_path());
    FILE* out = nullptr;
    if (!(out = sys::open_file(zip, "wb"))) throw Error(ExitCode::Error, "cannot create " + path_to_utf8(zip));
    mz_zip_archive w{};
    if (!mz_zip_writer_init_cfile(&w, out, 0)) {
        std::fclose(out);
        throw Error(ExitCode::Error, "cannot create " + path_to_utf8(zip));
    }
    std::string failure;
    for (const auto& [name, src] : entries) {
        if (!is_safe_archive_path(name)) {
            failure = "unsafe file name for a package: " + name;
            break;
        }
        FILE* in = nullptr;
        if (!(in = sys::open_file(src, "rb"))) {
            failure = "cannot read " + path_to_utf8(src);
            break;
        }
        const auto size = fs::file_size(src);
        const bool ok   = mz_zip_writer_add_cfile(&w, name.c_str(), in, size, nullptr, nullptr, 0,
                                                  static_cast<mz_uint>(MZ_DEFAULT_LEVEL), nullptr, 0, nullptr, 0);
        std::fclose(in);
        if (!ok) {
            failure = "cannot add " + name + " to the package";
            break;
        }
    }
    const bool finalized = failure.empty() && mz_zip_writer_finalize_archive(&w);
    mz_zip_writer_end(&w);
    std::fclose(out);
    if (!failure.empty() || !finalized) {
        std::error_code ec;
        fs::remove(zip, ec);
        throw Error(ExitCode::Error, failure.empty() ? "cannot write " + path_to_utf8(zip) : failure);
    }
    std::map<std::string, uint32_t> modes;
    for (const auto& [name, src] : entries) {
        bool exec = executables.count(name) > 0;
#ifndef _WIN32
        std::error_code ec;
        exec = exec || (fs::status(src, ec).permissions() & fs::perms::owner_exec) != fs::perms::none;
#endif
        modes[name] = 0100000u | (exec ? 0755u : 0644u);   // regular file
    }
    set_unix_modes(zip, modes);
}

std::vector<std::pair<std::string, fs::path>> directory_entries(const fs::path& dir)
{
    std::vector<std::pair<std::string, fs::path>> out;
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        if (!e.is_regular_file()) continue;
        out.emplace_back(path_to_utf8(fs::relative(e.path(), dir)), e.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<ArchiveEntry> list_archive(const fs::path& zip)
{
    ZipReader                 reader(zip);
    std::vector<ArchiveEntry> out;
    for (auto& e : validated_entries(reader.get())) out.push_back(std::move(e.info));
    return out;
}

std::vector<ExtractedFile> extract_archive(const fs::path& zip, const fs::path& destination,
                                           const ProgressFn& progress, const EntryFilter& filter)
{
    ZipReader  reader(zip);
    auto       entries = validated_entries(reader.get());   // the whole archive is validated, even if filtered
    if (filter)
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [&](const Entry& e) { return e.info.is_dir || !filter(e.info.path); }),
                      entries.end());

    uint64_t total = 0;
    for (const auto& e : entries) total += e.info.size;

    fs::create_directories(destination);
    const fs::path root = fs::weakly_canonical(destination);

    std::vector<ExtractedFile> files;
    uint64_t                   written = 0;

    for (const auto& e : entries) {
        const fs::path target = root / path_from_utf8(e.info.path);
        if (!path_is_within(target, root))   // defense in depth; is_safe_archive_path already guarantees it
            throw Error(ExitCode::IntegrityFailed, "archive entry escapes destination: " + e.info.path);

        if (e.info.is_dir) {
            fs::create_directories(target);
            continue;
        }
        fs::create_directories(target.parent_path());

        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) throw Error(ExitCode::Error, "cannot create " + path_to_utf8(target));

        struct Sink {
            std::ofstream*    out;
            Sha256            hash;
            uint64_t*         written;
            uint64_t          total;
            const ProgressFn* progress;
            bool              cancelled = false;
        } sink{&out, {}, &written, total, &progress};

        const auto write_cb = [](void* opaque, mz_uint64 /*ofs*/, const void* buf, size_t n) -> size_t {
            auto* s = static_cast<Sink*>(opaque);
            s->out->write(static_cast<const char*>(buf), static_cast<std::streamsize>(n));
            if (!*s->out) return 0;
            s->hash.update(buf, n);
            *s->written += n;
            if (*s->progress && !(*s->progress)(*s->written, s->total)) {
                s->cancelled = true;
                return 0;
            }
            return n;
        };

        const bool ok = mz_zip_reader_extract_to_callback(reader.get(), e.index, write_cb, &sink, 0);
        out.close();
        if (sink.cancelled) throw Error(ExitCode::Cancelled, "extraction cancelled");
        if (!ok || !out)
            throw Error(ExitCode::IntegrityFailed, "cannot extract " + e.info.path + " (corrupted archive?)");

        if (e.unix_mode) sys::set_executable(target, (e.unix_mode & 0111u) != 0);   // keeps programs runnable on Linux
        files.push_back({e.info.path, e.info.size, sink.hash.finish()});
    }
    return files;
}

} // namespace cyi
