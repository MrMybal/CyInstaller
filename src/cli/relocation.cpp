#include "relocation.hpp"

#include <cyi/fs_util.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include <string>

namespace cyi::cli {

std::optional<int> run_relocated_if_needed(const std::filesystem::path& install_dir, const std::wstring& extra_args)
{
#ifndef _WIN32
    // On Linux a running program can be replaced or deleted: no copy is needed.
    (void)install_dir;
    (void)extra_args;
    return std::nullopt;
#else
    const fs::path self = current_executable();
    if (!path_is_within(self, install_dir)) return std::nullopt;

    const fs::path temp = known_folders(Scope::User).temp;
    const fs::path dir  = create_unique_directory(sandbox_root() ? fs::temp_directory_path() : temp, L"cyinstall-");
    for (const wchar_t* name : {L"cyinstall.exe", L"cyinstall-ui.exe"}) {
        const fs::path src = self.parent_path() / name;
        std::error_code ec;
        if (fs::exists(src, ec)) fs::copy_file(src, dir / name, fs::copy_options::overwrite_existing);
    }

    // Same arguments, plus the relocation marker.
    int     argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring args;
    for (int i = 1; argv && i < argc; ++i) args += quote_argument(argv[i]) + L" ";
    if (argv) LocalFree(argv);
    args += extra_args + L" --relocated " + quote_argument(dir.wstring());

    // Do not keep the installation folder busy.
    SetCurrentDirectoryW(dir.c_str());
    return run_and_wait(dir / self.filename(), args, dir);
#endif
}

} // namespace cyi::cli
