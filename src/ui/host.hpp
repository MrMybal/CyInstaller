#pragma once

// The window of cyinstall-ui.exe: Win32 + DirectX 11 + Dear ImGui + CyUI.

#include <windows.h>

#include <filesystem>
#include <string>

namespace cyi::ui {

struct HostOptions {
    std::wstring title;
    float        width_dp  = 780.0f;
    float        height_dp = 560.0f;
    bool         hidden    = false;   // capture mode: render without showing the window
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
    void request_close() { close_requested_ = true; }
    bool close_requested() const { return close_requested_; }
    void clear_close_request() { close_requested_ = false; }
    HWND hwnd() const { return hwnd_; }

private:
    HWND hwnd_            = nullptr;
    bool close_requested_ = false;
};

} // namespace cyi::ui
