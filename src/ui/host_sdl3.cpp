// The window of cyinstall-ui on Linux: SDL3 + its renderer + Dear ImGui + CyUI (host.hpp).
//
// The SDL renderer draws with OpenGL when available and in software otherwise (a virtual machine,
// Xvfb for the screenshots of the tests). Screenshots read the frame before it is presented.

#include "host.hpp"

#include <cyi/platform.hpp>
#include <cyi/text.hpp>

#include "cyui_include.hpp"
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <SDL3/SDL.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <atomic>
#include <cstdio>
#include <mutex>

namespace cyi::ui {

namespace fs = std::filesystem;

namespace {

SDL_Window*   g_window   = nullptr;
SDL_Renderer* g_renderer = nullptr;
fs::path      g_capture;   // screenshot asked for the frame being drawn

SDL_Window* window_of(void* w) { return static_cast<SDL_Window*>(w); }

} // namespace

bool Host::create(const HostOptions& o)
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (scale <= 0.0f) scale = 1.0f;
    // `hidden` is ignored: a hidden window may not render on every driver, and the tests run in Xvfb.
    g_window = SDL_CreateWindow(narrow(o.title).c_str(), static_cast<int>(o.width_dp * scale), static_cast<int>(o.height_dp * scale),
                               o.resizable ? SDL_WINDOW_RESIZABLE : 0);
    if (!g_window) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    g_renderer = SDL_CreateRenderer(g_window, nullptr);
    if (!g_renderer) g_renderer = SDL_CreateRenderer(g_window, SDL_SOFTWARE_RENDERER);
    if (!g_renderer) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        SDL_DestroyWindow(g_window);
        g_window = nullptr;
        return false;
    }
    SDL_SetRenderVSync(g_renderer, 1);
    SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(g_window);
    window_ = g_window;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io    = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    cyui::Config config;
    config.themeKey = "mid-grey";
    config.density  = cyui::Density::comfortable;
    config.dpiScale = scale;
    cyui::apply(config);
    cyui::loadFonts();

    ImGui_ImplSDL3_InitForSDLRenderer(g_window, g_renderer);
    ImGui_ImplSDLRenderer3_Init(g_renderer);
    return true;
}

void Host::destroy()
{
    if (!window_) return;
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(g_renderer);
    SDL_DestroyWindow(g_window);
    g_renderer = nullptr;
    g_window   = nullptr;
    window_    = nullptr;
    SDL_Quit();
}

bool Host::begin_frame()
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        ImGui_ImplSDL3_ProcessEvent(&e);
        if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(g_window)))
            request_close();   // the application decides (an operation may be running)
    }
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    return true;
}

void Host::end_frame()
{
    cyui::renderNotifications();
    ImGui::Render();
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    SDL_SetRenderDrawColorFloat(g_renderer, bg.x, bg.y, bg.z, 1.0f);
    SDL_RenderClear(g_renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), g_renderer);

    if (!g_capture.empty()) {   // read before presenting: the back buffer is undefined afterwards
        if (SDL_Surface* frame = SDL_RenderReadPixels(g_renderer, nullptr)) {
            if (SDL_Surface* rgba = SDL_ConvertSurface(frame, SDL_PIXELFORMAT_RGBA32)) {
                auto* px = static_cast<unsigned char*>(rgba->pixels);
                for (int y = 0; y < rgba->h; ++y)
                    for (int x = 0; x < rgba->w; ++x) px[y * rgba->pitch + x * 4 + 3] = 255;   // opaque
                stbi_write_png(g_capture.c_str(), rgba->w, rgba->h, 4, rgba->pixels, rgba->pitch);
                SDL_DestroySurface(rgba);
            }
            SDL_DestroySurface(frame);
        }
        g_capture.clear();
    }
    SDL_RenderPresent(g_renderer);
}

void Host::set_title(const std::wstring& title) { SDL_SetWindowTitle(window_of(window_), narrow(title).c_str()); }

void Host::hide()
{
    SDL_HideWindow(window_of(window_));
    SDL_PumpEvents();
}

void Host::show() { SDL_ShowWindow(window_of(window_)); }

bool Host::capture_png(const fs::path& file)
{
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    g_capture = file;   // written at the end of this frame, which is the one being drawn
    return true;
}

// --- System services ----------------------------------------------------------------------------

std::optional<fs::path> pick_folder(const fs::path& start)
{
    struct State {
        std::mutex              mutex;
        std::atomic<bool>       done{false};
        std::optional<fs::path> result;
    } state;
    fs::path existing = start;
    std::error_code ec;
    while (!existing.empty() && !fs::exists(existing, ec) && existing != existing.parent_path()) existing = existing.parent_path();
    const std::string location = existing.string();
    SDL_ShowOpenFolderDialog(
        [](void* user, const char* const* files, int) {
            auto& s = *static_cast<State*>(user);
            {
                std::lock_guard lock(s.mutex);
                if (files && files[0]) s.result = fs::path(files[0]);
            }
            s.done = true;
        },
        &state, g_window, location.empty() ? nullptr : location.c_str(), false);
    // Modal like on Windows: events are pumped (the portal or zenity answers through them) until it closes.
    while (!state.done) {
        SDL_PumpEvents();
        SDL_Delay(15);
    }
    std::lock_guard lock(state.mutex);
    return state.result;
}

void open_path(const std::string& path_or_url)
{
    const fs::path opener = find_in_path("xdg-open");
    if (opener.empty()) return;
    try {
        launch_detached(opener, quote_argument(widen(path_or_url)), {});
    } catch (const std::exception&) {
    }
}

void show_message(const std::wstring& text, MessageIcon icon)
{
    const std::string t = narrow(text);
    std::fprintf(stderr, "%s\n", t.c_str());
    SDL_ShowSimpleMessageBox(icon == MessageIcon::error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, "CyInstaller", t.c_str(), nullptr);
}

} // namespace cyi::ui
