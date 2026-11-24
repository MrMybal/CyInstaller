#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

namespace cyi {

namespace fs = std::filesystem;

// Incremental SHA-256. Digests are returned as lowercase hexadecimal.
class Sha256 {
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&)            = delete;
    Sha256& operator=(const Sha256&) = delete;

    void        update(std::span<const std::byte> data);
    void        update(const void* data, size_t size);
    std::string finish();   // the object cannot be reused afterwards

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::string sha256_hex(std::span<const std::byte> data);
std::string sha256_file(const fs::path& file);

// SHA-512 of a file, lowercase hexadecimal (.NET publishes SHA-512 hashes).
std::string sha512_file(const fs::path& file);

} // namespace cyi
