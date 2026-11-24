// Setups for Linux (an ELF with the package appended) are not written yet (docs/11-roadmap.md,
// phase 7): `cyinstall pack` refuses, and a Linux executable is never seen as a setup.

#include "cyi/setup_package.hpp"

#include "cyi/error.hpp"

namespace cyi {

nlohmann::json pack_setup(const PackRequest&)
{
    throw Error(ExitCode::InvalidArgs, "building setups is not supported on Linux yet");
}

std::optional<nlohmann::json> embedded_setup_info() { return std::nullopt; }

EmbeddedSetup extract_embedded_setup(const fs::path&)
{
    throw Error(ExitCode::InvalidArgs, "this program is not a setup");
}

} // namespace cyi
