#pragma once

// Internal Windows helpers (not part of the public headers).

#include "cyi/error.hpp"
#include "cyi/text.hpp"

#include <windows.h>
#include <objbase.h>

#include <string>
#include <utility>

namespace cyi::win {

inline std::string format_error(DWORD code)
{
    wchar_t* buf = nullptr;
    const DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                         FORMAT_MESSAGE_IGNORE_INSERTS,
                                     nullptr, code, 0, reinterpret_cast<wchar_t*>(&buf), 0, nullptr);
    std::wstring msg = len ? std::wstring(buf, len) : L"";
    if (buf) LocalFree(buf);
    while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) msg.pop_back();
    return narrow(msg) + " (" + std::to_string(code) + ")";
}

[[noreturn]] inline void throw_error(const std::string& what, DWORD code = GetLastError(),
                                     ExitCode exit = ExitCode::Error)
{
    throw Error(exit, what + ": " + format_error(code));
}

// Owns a HANDLE closed with CloseHandle.
class Handle {
public:
    Handle() = default;
    explicit Handle(HANDLE h) noexcept : h_(h) {}
    Handle(const Handle&)            = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    Handle& operator=(Handle&& o) noexcept
    {
        if (this != &o) {
            reset();
            h_ = std::exchange(o.h_, nullptr);
        }
        return *this;
    }
    ~Handle() { reset(); }

    void reset() noexcept
    {
        if (valid()) CloseHandle(h_);
        h_ = nullptr;
    }
    HANDLE get() const noexcept { return h_; }
    bool   valid() const noexcept { return h_ != nullptr && h_ != INVALID_HANDLE_VALUE; }
    explicit operator bool() const noexcept { return valid(); }

private:
    HANDLE h_ = nullptr;
};

// Owns an HKEY.
class RegKey {
public:
    RegKey() = default;
    explicit RegKey(HKEY k) noexcept : k_(k) {}
    RegKey(const RegKey&)            = delete;
    RegKey& operator=(const RegKey&) = delete;
    RegKey(RegKey&& o) noexcept : k_(std::exchange(o.k_, nullptr)) {}
    ~RegKey()
    {
        if (k_) RegCloseKey(k_);
    }
    HKEY  get() const noexcept { return k_; }
    HKEY* out() noexcept { return &k_; }

private:
    HKEY k_ = nullptr;
};

// CoInitializeEx for the lifetime of the object.
class ComScope {
public:
    ComScope() : ok_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {}
    ~ComScope()
    {
        if (ok_) CoUninitialize();
    }
    ComScope(const ComScope&)            = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    bool ok_;
};

} // namespace cyi::win
