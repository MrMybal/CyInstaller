#include "cosign_runner.hpp"
#include "cyi/error.hpp"
#include "cyi/sha256.hpp"
#include "cyi/text.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <linux/memfd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

extern const unsigned char cyi_cosign_trust[];
extern const unsigned long long cyi_cosign_trust_size;

namespace cyi::detail {
const nlohmann::json& approved_cosign_binaries() {
    static const auto catalog = nlohmann::json::parse(cyi_cosign_trust, cyi_cosign_trust + cyi_cosign_trust_size);
    return catalog;
}
namespace {
[[noreturn]] void integrity_failure() {
    throw CosignIntegrityError("cosign integrity check failed; execution blocked; restore the approved official binary");
}
#ifdef _WIN32
struct File {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~File() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};
#else
struct File {
    int handle = -1;
    ~File() { if (handle >= 0) ::close(handle); }
};
#endif

// Windows denies writes/deletion for the lifetime of the verified file handle.
// Linux executes a sealed anonymous image containing exactly the bytes that were hashed.
// The source path is never reopened for execution on Linux, and no disk copy is required.
class VerifiedCosign {
    File source_;
#ifdef _WIN32
    std::vector<std::unique_ptr<File>> parents_;
#else
    File image_;
#endif
    fs::path executable_;
public:
    explicit VerifiedCosign(const fs::path& input) {
        const auto platform = os_name() + "-" + system_arch();
        const auto& binaries = approved_cosign_binaries().at("binaries");
        if (!binaries.contains(platform)) integrity_failure();
        const auto& approved = binaries.at(platform);
        const auto expected_size = approved.at("size").get<uint64_t>();
        std::error_code ec;
        const auto resolved = fs::canonical(input, ec);
        if (ec) integrity_failure();
        Sha256 hash;
        std::array<char, 64 * 1024> buffer;
        uint64_t total = 0;
#ifdef _WIN32
        source_.handle = CreateFileW(resolved.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        LARGE_INTEGER size{};
        if (source_.handle == INVALID_HANDLE_VALUE || !GetFileSizeEx(source_.handle, &size) ||
            size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) != expected_size) integrity_failure();
        const auto length = GetFinalPathNameByHandleW(source_.handle, nullptr, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!length) integrity_failure();
        std::wstring final_name(length, L'\0');
        const auto final_length = GetFinalPathNameByHandleW(source_.handle, final_name.data(), length, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!final_length || final_length >= length) integrity_failure();
        final_name.resize(final_length); executable_ = fs::path(final_name);
        // std::filesystem root parsing uses the DOS/UNC spelling for parent traversal.
        auto directory_name = final_name;
        if (directory_name.starts_with(L"\\\\?\\UNC\\")) directory_name = L"\\\\" + directory_name.substr(8);
        else if (directory_name.starts_with(L"\\\\?\\")) directory_name = directory_name.substr(4);
        // Hold every ancestor against renaming as well, so the checked pathname stays bound
        // to this file until CreateProcess has loaded it and the child has finished.
        std::vector<fs::path> parent_names;
        for (auto parent = fs::path(directory_name).parent_path(); !parent.empty();) {
            parent_names.push_back(parent);
            const auto next = parent.parent_path(); if (next == parent) break; parent = next;
        }
        std::reverse(parent_names.begin(), parent_names.end());
        for (const auto& parent : parent_names) {
            auto directory = std::make_unique<File>();
            const auto name = parent.native().starts_with(L"\\\\") ? L"\\\\?\\UNC\\" + parent.native().substr(2) : L"\\\\?\\" + parent.native();
            directory->handle = CreateFileW(name.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (directory->handle == INVALID_HANDLE_VALUE) integrity_failure();
            parents_.push_back(std::move(directory));
        }
        File current;
        current.handle = CreateFileW(executable_.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                     FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (current.handle == INVALID_HANDLE_VALUE) integrity_failure();
        std::swap(source_.handle, current.handle);
        if (!GetFileSizeEx(source_.handle, &size) || size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) != expected_size) integrity_failure();
        for (;;) {
            DWORD count = 0;
            if (!ReadFile(source_.handle, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) integrity_failure();
            if (!count) break;
            total += count;
            if (total > expected_size) integrity_failure();
            hash.update(buffer.data(), count);
        }
#else
        source_.handle = ::open(resolved.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        struct stat status{};
        if (source_.handle < 0 || ::fstat(source_.handle, &status) != 0 || !S_ISREG(status.st_mode) ||
            status.st_size < 0 || static_cast<uint64_t>(status.st_size) != expected_size) integrity_failure();
        image_.handle = static_cast<int>(::syscall(SYS_memfd_create, "cyinstaller-cosign", MFD_CLOEXEC | MFD_ALLOW_SEALING));
        if (image_.handle < 0) integrity_failure();
        if (image_.handle < 3) {
            const int reserved = ::fcntl(image_.handle, F_DUPFD_CLOEXEC, 3);
            ::close(image_.handle); image_.handle = reserved;
            if (reserved < 0) integrity_failure();
        }
        for (;;) {
            const auto count = ::read(source_.handle, buffer.data(), buffer.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) integrity_failure();
            if (!count) break;
            total += static_cast<uint64_t>(count);
            if (total > expected_size) integrity_failure();
            hash.update(buffer.data(), static_cast<size_t>(count));
            for (ssize_t offset = 0; offset < count;) {
                const auto written = ::write(image_.handle, buffer.data() + offset, static_cast<size_t>(count - offset));
                if (written < 0 && errno == EINTR) continue;
                if (written <= 0) integrity_failure();
                offset += written;
            }
        }
        if (::fchmod(image_.handle, 0500) != 0 ||
            ::fcntl(image_.handle, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) != 0) integrity_failure();
        executable_ = fs::path("/proc/self/fd") / std::to_string(image_.handle);
#endif
        if (total != expected_size || hash.finish() != approved.at("sha256").get<std::string>()) integrity_failure();
    }
    const fs::path& path() const { return executable_; }
    VerifiedCosign(const VerifiedCosign&) = delete;
    VerifiedCosign& operator=(const VerifiedCosign&) = delete;
};
}

std::string run_pinned_cosign(const fs::path& executable, const std::vector<std::string>& arguments,
                             const std::map<std::wstring, std::wstring>& environment) {
    VerifiedCosign verified(executable);
    std::wstring args;
    for (const auto& value : arguments) { if (!args.empty()) args += L" "; args += quote_argument(widen(value)); }
    RunOptions options; options.timeout = std::chrono::minutes(10);
    options.environment.assign(environment.begin(), environment.end());
    std::string output;
    options.on_output = [&](const std::string& line) { output += line + "\n"; };
    const auto result = run_captured(verified.path(), args, options);
    if (result.timed_out || result.exit_code != 0)
        throw Error(ExitCode::IntegrityFailed, "cosign did not complete successfully (exit " + std::to_string(result.exit_code) + ")");
    return output;
}
}
