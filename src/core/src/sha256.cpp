// SHA-256 (FIPS 180-4), portable. SHA-512 comes from Monocypher (monocypher-ed25519).

#include "cyi/sha256.hpp"

#include "cyi/error.hpp"
#include "cyi/text.hpp"

#include <monocypher-ed25519.h>

#include <array>
#include <cstring>
#include <fstream>
#include <vector>

namespace cyi {

namespace {

constexpr uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

constexpr uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

std::string to_hex(const uint8_t* digest, size_t size)
{
    static const char* hex = "0123456789abcdef";
    std::string        out;
    out.reserve(size * 2);
    for (size_t i = 0; i < size; ++i) {
        out += hex[digest[i] >> 4];
        out += hex[digest[i] & 0xF];
    }
    return out;
}

} // namespace

struct Sha256::Impl {
    std::array<uint32_t, 8> h{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<uint8_t, 64> block{};
    size_t                  used  = 0;   // bytes waiting in `block`
    uint64_t                total = 0;   // bytes hashed
    bool                    done  = false;

    void compress(const uint8_t* p)
    {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | uint32_t(p[i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i]              = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + s1 + ch + kK[i] + w[i];
            const uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = s0 + mj;
            hh = g;
            g  = f;
            f  = e;
            e  = d + t1;
            d  = c;
            c  = b;
            b  = a;
            a  = t1 + t2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }
};

Sha256::Sha256() : impl_(std::make_unique<Impl>()) {}

Sha256::~Sha256() = default;

void Sha256::update(std::span<const std::byte> data) { update(data.data(), data.size()); }

void Sha256::update(const void* data, size_t size)
{
    Impl& s = *impl_;
    if (s.done) throw Error(ExitCode::Error, "SHA-256 already finished");
    auto* p = static_cast<const uint8_t*>(data);
    s.total += size;
    if (s.used > 0) {
        const size_t n = std::min(size, 64 - s.used);
        std::memcpy(s.block.data() + s.used, p, n);
        s.used += n;
        p += n;
        size -= n;
        if (s.used < 64) return;
        s.compress(s.block.data());
        s.used = 0;
    }
    for (; size >= 64; p += 64, size -= 64) s.compress(p);
    std::memcpy(s.block.data(), p, size);
    s.used = size;
}

std::string Sha256::finish()
{
    Impl& s = *impl_;
    if (s.done) throw Error(ExitCode::Error, "SHA-256 already finished");
    const uint64_t bits = s.total * 8;
    s.block[s.used++]   = 0x80;
    if (s.used > 56) {
        std::memset(s.block.data() + s.used, 0, 64 - s.used);
        s.compress(s.block.data());
        s.used = 0;
    }
    std::memset(s.block.data() + s.used, 0, 56 - s.used);
    for (int i = 0; i < 8; ++i) s.block[56 + i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
    s.compress(s.block.data());
    s.done = true;
    uint8_t digest[32];
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j) digest[i * 4 + j] = static_cast<uint8_t>(s.h[i] >> (24 - 8 * j));
    return to_hex(digest, sizeof(digest));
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
    crypto_sha512_ctx ctx;
    crypto_sha512_init(&ctx);
    std::vector<char> buf(1 << 16);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        if (const auto n = in.gcount(); n > 0)
            crypto_sha512_update(&ctx, reinterpret_cast<const uint8_t*>(buf.data()), static_cast<size_t>(n));
    }
    uint8_t digest[64];
    crypto_sha512_final(&ctx, digest);
    return to_hex(digest, sizeof(digest));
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
