#include "cyi/error.hpp"

namespace cyi {

std::string_view exit_code_name(ExitCode code) noexcept
{
    switch (code) {
    case ExitCode::Ok:                    return "OK";
    case ExitCode::Error:                 return "ERROR";
    case ExitCode::InvalidArgs:           return "INVALID_ARGS";
    case ExitCode::InvalidManifest:       return "INVALID_MANIFEST";
    case ExitCode::IntegrityFailed:       return "INTEGRITY_FAILED";
    case ExitCode::NetworkError:          return "NETWORK_ERROR";
    case ExitCode::Cancelled:             return "CANCELLED";
    case ExitCode::AppRunning:            return "APP_RUNNING";
    case ExitCode::PrereqMissing:         return "PREREQ_MISSING";
    case ExitCode::ElevationDenied:       return "ELEVATION_DENIED";
    case ExitCode::Locked:                return "LOCKED";
    case ExitCode::NotInstalled:          return "NOT_INSTALLED";
    case ExitCode::DiskSpace:             return "DISK_SPACE";
    case ExitCode::VerifyFailed:          return "VERIFY_FAILED";
    case ExitCode::ProtocolTooOld:        return "PROTOCOL_TOO_OLD";
    case ExitCode::HookFailed:            return "HOOK_FAILED";
    case ExitCode::RolledBack:            return "ROLLED_BACK";
    case ExitCode::RollbackFailed:        return "ROLLBACK_FAILED";
    case ExitCode::AlreadyInstalled:      return "ALREADY_INSTALLED";
    case ExitCode::UpdateAvailable:       return "UPDATE_AVAILABLE";
    case ExitCode::SuccessRebootRequired: return "SUCCESS_REBOOT_REQUIRED";
    case ExitCode::UpdateReady:           return "UPDATE_READY";
    case ExitCode::RollbackSuggested:     return "ROLLBACK_SUGGESTED";
    }
    return "UNKNOWN";
}

Error::Error(ExitCode code, const std::string& message)
    : std::runtime_error(message), code_(code)
{
}

} // namespace cyi
