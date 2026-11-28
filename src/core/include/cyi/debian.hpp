#pragma once

#include "cyi/manifest.hpp"
#include "cyi/state.hpp"
#include "cyi/context.hpp"

namespace cyi {

// Linux .run remains the default. Debian packages own their files through dpkg;
// their updater downloads signed GitHub assets and installs a local .deb through APT.
std::string debian_version(const std::string& semver);
std::string debian_arch(const std::string& arch);
std::string debian_asset_name(const Manifest& manifest, const std::string& version, const std::string& platform);
bool valid_debian_package_name(const std::string& name);

void build_debian_package(const Manifest& manifest, const fs::path& manifest_file,
                         const fs::path& payload, const fs::path& engine_dir,
                         const std::string& version, const std::string& arch,
                         const fs::path& work, const fs::path& output, EventSink& events);

// Called only by the generated package's maintainer scripts. State stays outside
// dpkg-owned /opt files, and is refreshed after every external APT upgrade too.
nlohmann::json register_debian_package(const fs::path& install_dir, bool remove, EventSink& events);
void validate_debian_installation(const Receipt& receipt);
nlohmann::json apply_debian_package(const Receipt& receipt, const Manifest& next_manifest,
                                    const fs::path& file, const std::string& sha256, uint64_t size,
                                    const std::string& version, bool reinstall, bool relaunch,
                                    const std::string& relaunch_args, OperationContext& context,
                                    EventSink& events);
nlohmann::json uninstall_debian_package(const Receipt& receipt, bool purge,
                                        OperationContext& context, EventSink& events);

} // namespace cyi
