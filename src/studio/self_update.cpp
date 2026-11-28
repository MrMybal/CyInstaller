#include "self_update.hpp"
#include <cyi/error.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>

namespace cyi::studio {
fs::path self_update_engine(const fs::path& application_root) {
    const auto engine = application_root / "_cyinstall";
    const auto metadata = engine / "app-install.json";
    if (!fs::is_regular_file(metadata)) return {};
    const auto receipt = read_json_file(metadata);
    if (!receipt.is_object() || receipt.value("app_id", "") != kStudioAppId) return {};
    const auto updater = engine / exe_name("cyinstall-ui");
    return fs::is_regular_file(updater) ? updater : fs::path{};
}

void open_self_update(const fs::path& application_root, const std::string& language) {
    const auto updater = self_update_engine(application_root);
    if (updater.empty())
        throw Error(ExitCode::NotInstalled, "Use the Studio installer or managed portable archive to update Studio.");
    const auto args = L"--lang " + std::wstring(language == "fr" ? L"fr" : L"en") +
        L" update ui --wait-pid " + std::to_wstring(current_process_id()) + L" --relaunch";
    launch_detached(updater, args, application_root);
}
}
