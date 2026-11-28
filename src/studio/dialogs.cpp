#include "dialogs.hpp"
#include <cyi/text.hpp>
#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#else
#include <SDL3/SDL.h>
#include <atomic>
#include <mutex>
#endif

namespace cyi::studio {
std::optional<std::filesystem::path> pick_file(const std::filesystem::path& start) {
#ifdef _WIN32
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
    DWORD flags = 0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    const auto folder = std::filesystem::is_directory(start) ? start : start.parent_path();
    IShellItem* initial = nullptr;
    if (!folder.empty() && SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&initial)))) {
        dialog->SetFolder(initial); initial->Release();
    }
    std::optional<std::filesystem::path> result;
    if (SUCCEEDED(dialog->Show(GetActiveWindow()))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { result = path; CoTaskMemFree(path); }
            item->Release();
        }
    }
    dialog->Release();
    return result;
#else
    struct State { std::mutex mutex; std::atomic<bool> done{false}; std::optional<std::filesystem::path> result; } state;
    const auto location = start.string();
    SDL_ShowOpenFileDialog([](void* user, const char* const* files, int) {
        auto& s = *static_cast<State*>(user);
        { std::lock_guard lock(s.mutex); if (files && files[0]) s.result = files[0]; }
        s.done = true;
    }, &state, nullptr, nullptr, 0, location.empty() ? nullptr : location.c_str(), false);
    while (!state.done) { SDL_PumpEvents(); SDL_Delay(15); }
    std::lock_guard lock(state.mutex);
    return state.result;
#endif
}
}
