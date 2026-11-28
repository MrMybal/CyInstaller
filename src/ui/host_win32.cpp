#include "host.hpp"

#include "cyui_include.hpp"
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wincodec.h>

#include <vector>

#include <cyi/text.hpp>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace cyi::ui {

namespace fs = std::filesystem;

namespace {

ID3D11Device*           g_device    = nullptr;
ID3D11DeviceContext*    g_context   = nullptr;
IDXGISwapChain*         g_swapchain = nullptr;
ID3D11RenderTargetView* g_target    = nullptr;
UINT                    g_resize_w = 0, g_resize_h = 0;
Host*                   g_host      = nullptr;

bool create_target()
{
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    const HRESULT hr = g_device->CreateRenderTargetView(back, nullptr, &g_target);
    back->Release();
    return SUCCEEDED(hr);
}

void release_target()
{
    if (g_target) g_target->Release();
    g_target = nullptr;
}

bool create_device(HWND hwnd)
{
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount                        = 2;
    sd.BufferDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator   = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage                        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow                       = hwnd;
    sd.SampleDesc.Count                   = 1;
    sd.Windowed                           = TRUE;
    sd.SwapEffect                         = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[]      = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL       level{};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd,
                                               &g_swapchain, &g_device, &level, &g_context);
    if (FAILED(hr))   // no usable GPU (virtual machine, remote session): software rendering
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd,
                                           &g_swapchain, &g_device, &level, &g_context);
    return SUCCEEDED(hr) && create_target();
}

void release_device()
{
    release_target();
    if (g_swapchain) g_swapchain->Release();
    if (g_context) g_context->Release();
    if (g_device) g_device->Release();
    g_swapchain = nullptr;
    g_context   = nullptr;
    g_device    = nullptr;
}

LRESULT WINAPI window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) {
            g_resize_w = LOWORD(lp);
            g_resize_h = HIWORD(lp);
        }
        return 0;
    case WM_DPICHANGED: {
        if (ImGui::GetCurrentContext()) cyui::applyDpi(static_cast<float>(HIWORD(wp)) / 96.0f);
        const auto* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_CLOSE:   // the application decides (an operation may be running)
        if (g_host) g_host->request_close();
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool Host::create(const HostOptions& o)
{
    g_host = this;
    HWND hwnd_ = nullptr;
    ImGui_ImplWin32_EnableDpiAwareness();

    HINSTANCE   inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style         = CS_CLASSDC;
    wc.lpfnWndProc   = window_proc;
    wc.hInstance     = inst;
    wc.hIcon         = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm       = wc.hIcon;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"CyInstallerWindow";
    RegisterClassExW(&wc);

    // Size in design units, scaled for the monitor that will show the window.
    POINT         pt{0, 0};
    const HMONITOR mon   = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    const float    scale = ImGui_ImplWin32_GetDpiScaleForMonitor(mon);
    const DWORD    style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX |
                           (o.resizable ? WS_THICKFRAME | WS_MAXIMIZEBOX : 0);
    RECT           rc{0, 0, static_cast<LONG>(o.width_dp * scale), static_cast<LONG>(o.height_dp * scale)};
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    const int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
    const int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2;
    hwnd_ = CreateWindowExW(0, wc.lpszClassName, o.title.c_str(), style, x, y, w, h, nullptr, nullptr, inst, nullptr);
    window_ = hwnd_;
    if (!hwnd_ || !create_device(hwnd_)) {
        release_device();
        return false;
    }
    if (!o.hidden) {
        BOOL dark = TRUE;   // dark title bar, matching the default theme
        DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        ShowWindow(hwnd_, SW_SHOWDEFAULT);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
    }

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

    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplDX11_Init(g_device, g_context);
    return true;
}

void Host::destroy()
{
    if (!static_cast<HWND>(window_)) return;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    release_device();
    DestroyWindow(static_cast<HWND>(window_));
    UnregisterClassW(L"CyInstallerWindow", GetModuleHandleW(nullptr));
    window_ = nullptr;
}

bool Host::begin_frame()
{
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (msg.message == WM_QUIT) return false;
    }
    if (g_resize_w != 0 && g_resize_h != 0) {
        release_target();
        g_swapchain->ResizeBuffers(0, g_resize_w, g_resize_h, DXGI_FORMAT_UNKNOWN, 0);
        g_resize_w = g_resize_h = 0;
        create_target();
    }
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    return true;
}

void Host::end_frame()
{
    cyui::renderNotifications();
    ImGui::Render();
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    const float  clear[4] = {bg.x, bg.y, bg.z, 1.0f};
    g_context->OMSetRenderTargets(1, &g_target, nullptr);
    g_context->ClearRenderTargetView(g_target, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_swapchain->Present(1, 0);
}

void Host::set_title(const std::wstring& title) { SetWindowTextW(static_cast<HWND>(window_), title.c_str()); }

void Host::hide() { ShowWindow(static_cast<HWND>(window_), SW_HIDE); }

void Host::show() { ShowWindow(static_cast<HWND>(window_), SW_SHOW); }

bool Host::capture_png(const std::filesystem::path& file)
{
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    D3D11_TEXTURE2D_DESC desc{};
    back->GetDesc(&desc);
    desc.Usage          = D3D11_USAGE_STAGING;
    desc.BindFlags      = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags      = 0;
    ID3D11Texture2D* staging = nullptr;
    if (FAILED(g_device->CreateTexture2D(&desc, nullptr, &staging))) {
        back->Release();
        return false;
    }
    g_context->CopyResource(staging, back);
    back->Release();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(g_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
        staging->Release();
        return false;
    }
    // RGBA -> BGRA for WIC, alpha forced opaque.
    std::vector<BYTE> pixels(static_cast<size_t>(desc.Width) * desc.Height * 4);
    for (UINT y = 0; y < desc.Height; ++y) {
        const BYTE* row = static_cast<const BYTE*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
        BYTE*       out = &pixels[static_cast<size_t>(y) * desc.Width * 4];
        for (UINT x = 0; x < desc.Width; ++x) {
            out[x * 4 + 0] = row[x * 4 + 2];
            out[x * 4 + 1] = row[x * 4 + 1];
            out[x * 4 + 2] = row[x * 4 + 0];
            out[x * 4 + 3] = 255;
        }
    }
    g_context->Unmap(staging, 0);
    staging->Release();

    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return false;
    bool                  ok      = false;
    IWICStream*           stream  = nullptr;
    IWICBitmapEncoder*    encoder = nullptr;
    IWICBitmapFrameEncode* frame  = nullptr;
    if (SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(desc.Width, desc.Height))) {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        ok = SUCCEEDED(frame->SetPixelFormat(&format)) &&
             SUCCEEDED(frame->WritePixels(desc.Height, desc.Width * 4, static_cast<UINT>(pixels.size()), pixels.data())) &&
             SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    }
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    factory->Release();
    return ok;
}

std::optional<fs::path> pick_folder(const fs::path& start)
{
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return std::nullopt;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    // Start in the nearest existing parent.
    fs::path existing = start;
    std::error_code ec;
    while (!existing.empty() && !fs::exists(existing, ec) && existing != existing.parent_path()) existing = existing.parent_path();
    IShellItem* folder = nullptr;
    if (!existing.empty() && SUCCEEDED(SHCreateItemFromParsingName(existing.c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
        dlg->SetFolder(folder);
        folder->Release();
    }
    std::optional<fs::path> out;
    if (SUCCEEDED(dlg->Show(GetActiveWindow()))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                out = fs::path(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return out;
}

void open_path(const std::string& path_or_url)
{
    ShellExecuteW(nullptr, L"open", widen(path_or_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void show_message(const std::wstring& text, MessageIcon icon)
{
    MessageBoxW(nullptr, text.c_str(), L"CyInstaller", MB_OK | (icon == MessageIcon::error ? MB_ICONERROR : MB_ICONINFORMATION));
}

} // namespace cyi::ui
