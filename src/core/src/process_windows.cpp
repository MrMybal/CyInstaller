#include "cyi/platform.hpp"

#include "cyi/text.hpp"
#include "win_util.hpp"

#include <tlhelp32.h>

#include <algorithm>
#include <set>
#include <thread>

namespace cyi {
namespace {

fs::path process_image(DWORD pid)
{
    win::Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!h) return {};
    wchar_t buf[32768];
    DWORD   size = static_cast<DWORD>(std::size(buf));
    if (!QueryFullProcessImageNameW(h.get(), 0, buf, &size)) return {};
    return fs::path(std::wstring(buf, size));
}

// A process that cannot be opened is not a process that is gone: one running with more rights (the
// application started as administrator) refuses, and is still there.
bool is_running(uint32_t pid)
{
    win::Handle h(OpenProcess(SYNCHRONIZE, FALSE, pid));
    if (h) return WaitForSingleObject(h.get(), 0) == WAIT_TIMEOUT;
    if (GetLastError() != ERROR_ACCESS_DENIED) return false;   // ERROR_INVALID_PARAMETER: no such process
    win::Handle query(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    DWORD       code = 0;
    if (query && GetExitCodeProcess(query.get(), &code)) return code == STILL_ACTIVE;
    return true;
}

std::vector<ProcessInfo> still_running(const std::vector<ProcessInfo>& processes)
{
    std::vector<ProcessInfo> out;
    std::copy_if(processes.begin(), processes.end(), std::back_inserter(out),
                 [](const ProcessInfo& p) { return is_running(p.pid); });
    return out;
}

} // namespace

std::vector<ProcessInfo> find_processes(const fs::path& dir, const std::vector<std::string>& extra_names,
                                        const fs::path& exclude_dir)
{
    std::vector<ProcessInfo> found;
    win::Handle              snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snap) return found;

    const DWORD     self = GetCurrentProcessId();
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap.get(), &pe); ok; ok = Process32NextW(snap.get(), &pe)) {
        if (pe.th32ProcessID == self || pe.th32ProcessID == 0) continue;

        const bool by_name = std::any_of(extra_names.begin(), extra_names.end(),
                                         [&](const std::string& n) { return iequals(widen(n), pe.szExeFile); });
        const fs::path image = process_image(pe.th32ProcessID);
        bool by_dir = !image.empty() && !dir.empty() && path_is_within(image, dir);
        if (by_dir && !exclude_dir.empty() && path_is_within(image, exclude_dir)) by_dir = false;

        if (by_dir || by_name) found.push_back({pe.th32ProcessID, image.empty() ? fs::path(pe.szExeFile) : image});
    }
    return found;
}

std::vector<ProcessInfo> close_processes(const std::vector<ProcessInfo>& processes, std::chrono::seconds timeout)
{
    if (processes.empty()) return {};
    std::set<DWORD> pids;
    for (const auto& p : processes) pids.insert(p.pid);

    struct Ctx {
        std::set<DWORD>* pids;
    } ctx{&pids};
    EnumWindows(
        [](HWND hwnd, LPARAM param) -> BOOL {
            auto* c   = reinterpret_cast<Ctx*>(param);
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (c->pids->count(pid) && GetWindow(hwnd, GW_OWNER) == nullptr) PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (still_running(processes).empty()) return {};
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    return still_running(processes);
}

std::vector<ProcessInfo> terminate_processes(const std::vector<ProcessInfo>& processes)
{
    for (const auto& p : processes) {
        win::Handle h(OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, p.pid));
        if (h && TerminateProcess(h.get(), 1)) WaitForSingleObject(h.get(), 5000);
    }
    return still_running(processes);
}

bool wait_for_process_exit(uint32_t pid, std::chrono::milliseconds timeout)
{
    win::Handle h(OpenProcess(SYNCHRONIZE, FALSE, pid));
    if (h) return WaitForSingleObject(h.get(), static_cast<DWORD>(timeout.count())) == WAIT_OBJECT_0;
    if (GetLastError() != ERROR_ACCESS_DENIED) return true;   // already gone
    // It exists but may not be waited on (more rights than this process): look at it now and then.
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (is_running(pid)) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    return true;
}

std::wstring quote_argument(const std::wstring& arg)
{
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for (size_t i = 0;; ++i) {
        size_t backslashes = 0;
        while (i < arg.size() && arg[i] == L'\\') {
            ++i;
            ++backslashes;
        }
        if (i == arg.size()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (arg[i] == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out += L'"';
        } else {
            out.append(backslashes, L'\\');
            out += arg[i];
        }
    }
    out += L'"';
    return out;
}

void schedule_delayed_delete(const std::vector<DelayedDelete>& items)
{
    if (items.empty()) return;
    std::wstring script = L"ping -n 3 127.0.0.1 >nul";
    for (const auto& item : items) {
        const std::wstring quoted = L"\"" + item.path.wstring() + L"\"";
        std::error_code    ec;
        if (!fs::is_directory(item.path, ec)) script += L" & del /f /q " + quoted;
        else script += (item.recursive ? L" & rmdir /s /q " : L" & rmdir /q ") + quoted;
    }
    script += L" & exit 0";
    wchar_t sysdir[MAX_PATH];
    GetSystemDirectoryW(sysdir, MAX_PATH);
    const fs::path cmd          = fs::path(sysdir) / L"cmd.exe";   // the one of the system, whatever %ComSpec% says
    std::wstring   command_line = quote_argument(cmd.wstring()) + L" /d /s /c \"" + script + L"\"";

    STARTUPINFOW        si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    DWORD flags = CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | CREATE_BREAKAWAY_FROM_JOB;
    BOOL  ok    = CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, FALSE, flags, nullptr, sysdir, &si, &pi);
    if (!ok) {   // not allowed to break away from the job: try without
        flags &= ~static_cast<DWORD>(CREATE_BREAKAWAY_FROM_JOB);
        ok = CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, FALSE, flags, nullptr, sysdir, &si, &pi);
    }
    if (ok) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int run_and_wait(const fs::path& exe, const std::wstring& args, const fs::path& working_dir)
{
    std::wstring command_line = quote_argument(exe.wstring()) + (args.empty() ? L"" : L" " + args);

    STARTUPINFOW si{sizeof(si)};
    si.dwFlags    = STARTF_USESTDHANDLES;
    si.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError  = GetStdHandle(STD_ERROR_HANDLE);
    for (HANDLE h : {si.hStdInput, si.hStdOutput, si.hStdError})
        if (h && h != INVALID_HANDLE_VALUE) SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, TRUE, 0, nullptr,
                        working_dir.empty() ? nullptr : working_dir.c_str(), &si, &pi))
        win::throw_error("cannot start " + path_to_utf8(exe));
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

} // namespace cyi
