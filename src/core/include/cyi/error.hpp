#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

namespace cyi {

// Process exit codes. Their meaning never changes (see docs/07-cli.md §4).
enum class ExitCode : int {
    Ok                    = 0,
    Error                 = 1,
    InvalidArgs           = 2,
    InvalidManifest       = 3,
    IntegrityFailed       = 4,
    NetworkError          = 5,
    Cancelled             = 6,
    AppRunning            = 7,
    PrereqMissing         = 8,
    ElevationDenied       = 9,
    Locked                = 10,
    NotInstalled          = 11,
    DiskSpace             = 12,
    VerifyFailed          = 13,
    ProtocolTooOld        = 14,
    HookFailed            = 15,
    RolledBack            = 16,
    RollbackFailed        = 17,
    AlreadyInstalled      = 18,
    UpdateAvailable       = 100,
    SuccessRebootRequired = 101,
    UpdateReady           = 102,
};

std::string_view exit_code_name(ExitCode code) noexcept;

class Error : public std::runtime_error {
public:
    Error(ExitCode code, const std::string& message);
    ExitCode code() const noexcept { return code_; }

private:
    ExitCode code_;
};

} // namespace cyi
