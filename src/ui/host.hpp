#pragma once

// The window of cyinstall-ui: Dear ImGui + CyUI on Win32 + DirectX 11 (host_win32.cpp) or on SDL3
// and its renderer (host_sdl3.cpp, Linux).

#include <filesystem>
#include <optional>
#include <string>

namespace cyi::ui {

struct HostOptions {
    std::wstring title;
    float        width_dp  = 780.0f;
    float        height_dp = 560.0f;
    bool         hidden    = false;   // capture mode: render without showing the window (Windows)
    bool         resizable = false;
};

class Host {
public:
    bool create(const HostOptions& options);
    void destroy();

    // Returns false once the window was closed.
    bool begin_frame();
    void end_frame();

    // Writes the last rendered frame as PNG.
    bool capture_png(const std::filesystem::path& file);

    void set_title(const std::wstring& title);
    void hide();   // while an elevated copy does the work
    void show();
    void request_close() { close_requested_ = true; }
    bool close_requested() const { return close_requested_; }
    void clear_close_request() { close_requested_ = false; }

private:
    void* window_         = nullptr;   // HWND or SDL_Window*
    bool  close_requested_ = false;
};

// System services of the interface, implemented with the host.
std::optional<std::filesystem::path> pick_folder(const std::filesystem::path& start);   // folder picker
void open_path(const std::string& path_or_url);                                          // browser, file manager
enum class MessageIcon { info, error };
void show_message(const std::wstring& text, MessageIcon icon);                           // before the window exists

} // namespace cyi::ui
