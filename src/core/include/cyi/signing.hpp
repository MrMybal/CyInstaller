#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

// Ed25519 signatures of update.json (docs/09-security.md §3).
//
//   public key : "ed25519:<base64 of 32 bytes>"          (manifest signing.publisher_key)
//   secret key : "ed25519-secret:<base64 of 32-byte seed>" (CI secret, never in a repository)
//   signature  : base64 of 64 bytes, one line            (update.json.sig)

std::string               base64_encode(std::span<const uint8_t> data);
std::vector<uint8_t>      base64_decode(std::string_view text);   // throws Error(InvalidArgs) on bad input

struct KeyPair {
    std::string public_key;   // "ed25519:..."
    std::string secret_key;   // "ed25519-secret:..."
};

KeyPair     generate_key_pair();
std::string public_key_of(const std::string& secret_key);

// Signs `data`; returns the base64 signature.
std::string sign_data(std::span<const uint8_t> data, const std::string& secret_key);

// True only if `signature` (base64) is a valid signature of `data` by `public_key`.
bool verify_signature(std::span<const uint8_t> data, const std::string& signature, const std::string& public_key) noexcept;

std::vector<uint8_t> read_file_bytes(const fs::path& file);

} // namespace cyi
