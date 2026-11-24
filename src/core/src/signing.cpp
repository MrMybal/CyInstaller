#include "cyi/signing.hpp"

#include "cyi/error.hpp"
#include "cyi/text.hpp"

#include <monocypher-ed25519.h>
#include <monocypher.h>

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <fstream>
#include <string>

namespace cyi {
namespace {

constexpr std::string_view kPublicPrefix = "ed25519:";
constexpr std::string_view kSecretPrefix = "ed25519-secret:";
constexpr char             kAlphabet[]   = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::array<uint8_t, 32> decode_fixed32(std::string_view text, std::string_view prefix, const char* what)
{
    if (text.substr(0, prefix.size()) != prefix)
        throw Error(ExitCode::InvalidArgs, std::string("invalid ") + what + " (expected \"" + std::string(prefix) + "...\")");
    const auto bytes = base64_decode(text.substr(prefix.size()));
    if (bytes.size() != 32) throw Error(ExitCode::InvalidArgs, std::string("invalid ") + what + " (wrong length)");
    std::array<uint8_t, 32> out{};
    std::copy(bytes.begin(), bytes.end(), out.begin());
    return out;
}

// Expands a 32-byte seed into Monocypher's 64-byte secret key.
void expand_secret(const std::array<uint8_t, 32>& seed, uint8_t secret[64], uint8_t public_key[32])
{
    uint8_t copy[32];
    std::copy(seed.begin(), seed.end(), copy);
    crypto_ed25519_key_pair(secret, public_key, copy);   // wipes `copy`
}

std::string trim(std::string_view s)
{
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\n' || s.front() == '\r')) s.remove_prefix(1);
    return std::string(s);
}

} // namespace

std::string base64_encode(std::span<const uint8_t> data)
{
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        const uint32_t n = (uint32_t(data[i]) << 16) | (i + 1 < data.size() ? uint32_t(data[i + 1]) << 8 : 0) |
                           (i + 2 < data.size() ? uint32_t(data[i + 2]) : 0);
        out += kAlphabet[(n >> 18) & 63];
        out += kAlphabet[(n >> 12) & 63];
        out += i + 1 < data.size() ? kAlphabet[(n >> 6) & 63] : '=';
        out += i + 2 < data.size() ? kAlphabet[n & 63] : '=';
    }
    return out;
}

std::vector<uint8_t> base64_decode(std::string_view text)
{
    const std::string s = trim(text);
    if (s.size() % 4 != 0) throw Error(ExitCode::InvalidArgs, "invalid base64 text");
    std::vector<uint8_t> out;
    out.reserve(s.size() / 4 * 3);
    for (size_t i = 0; i < s.size(); i += 4) {
        uint32_t n   = 0;
        int      pad = 0;
        for (size_t j = 0; j < 4; ++j) {
            const char c = s[i + j];
            uint32_t   v = 0;
            if (c == '=') {
                if (i + 4 != s.size() || j < 2) throw Error(ExitCode::InvalidArgs, "invalid base64 text");
                ++pad;
            } else {
                const char* p = std::char_traits<char>::find(kAlphabet, 64, c);
                if (!p || pad) throw Error(ExitCode::InvalidArgs, "invalid base64 text");
                v = static_cast<uint32_t>(p - kAlphabet);
            }
            n = (n << 6) | v;
        }
        out.push_back(static_cast<uint8_t>(n >> 16));
        if (pad < 2) out.push_back(static_cast<uint8_t>(n >> 8));
        if (pad < 1) out.push_back(static_cast<uint8_t>(n));
    }
    return out;
}

KeyPair generate_key_pair()
{
    std::array<uint8_t, 32> seed{};
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, seed.data(), static_cast<ULONG>(seed.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw Error(ExitCode::Error, "cannot generate random bytes");
    uint8_t secret[64], pub[32];
    expand_secret(seed, secret, pub);
    KeyPair kp{std::string(kPublicPrefix) + base64_encode(pub), std::string(kSecretPrefix) + base64_encode(seed)};
    crypto_wipe(secret, sizeof(secret));
    crypto_wipe(seed.data(), seed.size());
    return kp;
}

std::string public_key_of(const std::string& secret_key)
{
    auto    seed = decode_fixed32(trim(secret_key), kSecretPrefix, "secret key");
    uint8_t secret[64], pub[32];
    expand_secret(seed, secret, pub);
    crypto_wipe(secret, sizeof(secret));
    crypto_wipe(seed.data(), seed.size());
    return std::string(kPublicPrefix) + base64_encode(pub);
}

std::string sign_data(std::span<const uint8_t> data, const std::string& secret_key)
{
    auto    seed = decode_fixed32(trim(secret_key), kSecretPrefix, "secret key");
    uint8_t secret[64], pub[32], sig[64];
    expand_secret(seed, secret, pub);
    crypto_ed25519_sign(sig, secret, data.data(), data.size());
    crypto_wipe(secret, sizeof(secret));
    crypto_wipe(seed.data(), seed.size());
    return base64_encode(sig);
}

bool verify_signature(std::span<const uint8_t> data, const std::string& signature, const std::string& public_key) noexcept
{
    try {
        const auto pub = decode_fixed32(trim(public_key), kPublicPrefix, "public key");
        const auto sig = base64_decode(signature);
        if (sig.size() != 64) return false;
        return crypto_ed25519_check(sig.data(), pub.data(), data.data(), data.size()) == 0;
    } catch (...) {
        return false;
    }
}

std::vector<uint8_t> read_file_bytes(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) throw Error(ExitCode::Error, "cannot read " + path_to_utf8(file));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace cyi
