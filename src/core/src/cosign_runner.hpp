#pragma once
#include "cyi/platform.hpp"
#include "cyi/error.hpp"
#include <map>
#include <nlohmann/json.hpp>

namespace cyi::detail {
// A damaged verifier is not a damaged metadata cache: never hide it behind an offline fallback.
class CosignIntegrityError final : public Error {
public:
    explicit CosignIntegrityError(const std::string& message) : Error(ExitCode::IntegrityFailed, message) {}
};
// Compiled trust anchors, never loaded from the application's writable files.
const nlohmann::json& approved_cosign_binaries();
// Checks the entire binary anew for every command, including version/public-key/initialize.
std::string run_pinned_cosign(const fs::path& executable, const std::vector<std::string>& arguments,
                             const std::map<std::wstring, std::wstring>& environment = {});
}
