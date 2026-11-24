// Test application that uses client/cyinstall_client.hpp the way a real application would.
//   ClientApp.exe --check     prints the update status, exit code = the updater's
//   ClientApp.exe --update    downloads, starts the updater (apply on exit, relaunch with --wait) and quits
//   ClientApp.exe --wait      stays alive (to be closed by the updater)
//   ClientApp.exe --startup   startup_check() without relaunch; --confirm: confirm()
// When restarted by the updater, it appends its arguments to %CYI_CLIENT_MARKER%.
#include "cyinstall_client.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

int wmain(int argc, wchar_t** argv)
{
    if (auto from = cyinstall::updated_from()) {
        wchar_t* marker = nullptr;
        size_t   len    = 0;
        if (_wdupenv_s(&marker, &len, L"CYI_CLIENT_MARKER") == 0 && marker) {
            FILE* f = nullptr;
            if (_wfopen_s(&f, marker, L"a, ccs=UTF-8") == 0 && f) {
                fwprintf(f, L"updated-from=%ls\n", from->c_str());
                fclose(f);
            }
            std::free(marker);
        }
    }
    const std::wstring mode = argc > 1 ? argv[1] : L"";

    if (mode == L"--check") {
        if (!cyinstall::installed()) {
            std::printf("not installed by CyInstaller\n");
            return 2;
        }
        const cyinstall::Result r = cyinstall::check(false);
        std::printf("status=%s latest=%s severity=%s security=%d mandatory=%d\n", cyinstall::json_string(r.json, "status").c_str(),
                    cyinstall::json_string(r.json, "latest_version").c_str(), cyinstall::json_string(r.json, "severity").c_str(),
                    cyinstall::json_bool(r.json, "security"), cyinstall::json_bool(r.json, "mandatory"));
        return r.exit_code;
    }
    if (mode == L"--startup") {   // without relaunch: 1 = the rollback window was opened
        const bool window = cyinstall::startup_check(false);
        std::printf("startup window=%d\n", window);
        return window ? 1 : 0;
    }
    if (mode == L"--confirm") {
        const cyinstall::Result r = cyinstall::confirm();
        std::printf("confirm status=%s\n", cyinstall::json_string(r.json, "status").c_str());
        return r.exit_code;
    }
    if (mode == L"--update") {
        const cyinstall::Result d = cyinstall::download();
        if (!d.update_ready()) {
            std::printf("download failed: %d %s\n", d.exit_code, cyinstall::json_string(d.json, "message").c_str());
            return 1;
        }
        return cyinstall::apply_on_exit(true, L"--wait") ? 0 : 1;   // then quit: the updater waits for us
    }
    for (int i = 1; i < argc; ++i)
        if (std::wstring(argv[i]) == L"--wait") std::this_thread::sleep_for(std::chrono::minutes(5));
    return 0;
}
