#include "cyi/sha256.hpp"

#include "win_util.hpp"

#include <bcrypt.h>

#include <fstream>
#include <vector>

namespace cyi {

struct Sha256::Impl {
    BCRYPT_ALG_HANDLE  alg  = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool               done = false;

    ~Impl()
    {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
};

Sha256::Sha256() : impl_(std::make_unique<Impl>())
{
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&impl_->alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) ||
        !BCRYPT_SUCCESS(BCryptCreateHash(impl_->alg, &impl_->hash, nullptr, 0, nullptr, 0, 0)))
        throw Error(ExitCode::Error, "cannot initialize SHA-256 (BCrypt)");
}

Sha256::~Sha256() = default;

void Sha256::update(std::span<const std::byte> data) { update(data.data(), data.size()); }

void Sha256::update(const void* data, size_t size)
{
    auto* p = static_cast<UCHAR*>(const_cast<void*>(data));
    while (size > 0) {
        const ULONG chunk = static_cast<ULONG>(std::min<size_t>(size, 1u << 30));
        if (!BCRYPT_SUCCESS(BCryptHashData(impl_->hash, p, chunk, 0)))
            throw Error(ExitCode::Error, "SHA-256 update failed");
        p += chunk;
        size -= chunk;
    }
}

std::string Sha256::finish()
{
    if (impl_->done) throw Error(ExitCode::Error, "SHA-256 already finished");
    UCHAR digest[32];
    if (!BCRYPT_SUCCESS(BCryptFinishHash(impl_->hash, digest, sizeof(digest), 0)))
        throw Error(ExitCode::Error, "SHA-256 finish failed");
    impl_->done = true;
    static const char* hex = "0123456789abcdef";
    std::string        out;
    out.reserve(64);
    for (UCHAR b : digest) {
        out += hex[b >> 4];
        out += hex[b & 0xF];
    }
    return out;
}

std::string sha256_hex(std::span<const std::byte> data)
{
    Sha256 h;
    h.update(data);
    return h.finish();
}

std::string sha512_file(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) throw Error(ExitCode::Error, "cannot read " + path_to_utf8(file));
    BCRYPT_ALG_HANDLE  alg  = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA512_ALGORITHM, nullptr, 0)) ||
        !BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0))) {
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        throw Error(ExitCode::Error, "cannot initialize SHA-512 (BCrypt)");
    }
    std::vector<char> buf(1 << 16);
    bool              ok = true;
    while (in && ok) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        if (const auto n = in.gcount(); n > 0)
            ok = BCRYPT_SUCCESS(BCryptHashData(hash, reinterpret_cast<UCHAR*>(buf.data()), static_cast<ULONG>(n), 0));
    }
    UCHAR digest[64];
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) throw Error(ExitCode::Error, "SHA-512 failed");
    static const char* hex = "0123456789abcdef";
    std::string        out;
    for (UCHAR b : digest) {
        out += hex[b >> 4];
        out += hex[b & 0xF];
    }
    return out;
}

std::string sha256_file(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) throw Error(ExitCode::Error, "cannot read " + path_to_utf8(file));
    Sha256            h;
    std::vector<char> buf(1 << 16);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        if (const auto n = in.gcount(); n > 0) h.update(buf.data(), static_cast<size_t>(n));
    }
    return h.finish();
}

} // namespace cyi
