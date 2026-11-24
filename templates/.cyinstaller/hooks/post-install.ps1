# Example hook: run by CyInstaller after the installation (manifest: hooks.post_install).
# Shipped in .cyinstaller/hooks/, installed in {install_dir}/_hooks/.
#
# The engine passes the context in environment variables (docs/03-manifest.md §12):
#   CYI_OPERATION      install, update, repair, modify, uninstall
#   CYI_APP_ID, CYI_VERSION, CYI_PREVIOUS_VERSION
#   CYI_INSTALL_DIR, CYI_CONFIG_DIR, CYI_DATA_DIR, CYI_CACHE_DIR, CYI_LOGS_DIR
#   CYI_OPTIONS_FILE   JSON with the options and components chosen
#   CYI_SCOPE          user / machine
#   CYI_UI             gui, console or silent (never wait for input in silent)
# The output goes to the operation's log. Exit code 0 = success; otherwise on_failure decides
# (rollback, warn or ignore).
$ErrorActionPreference = 'Stop'

$options = Get-Content $env:CYI_OPTIONS_FILE -Raw | ConvertFrom-Json
Write-Host "post-install of $env:CYI_APP_ID $env:CYI_VERSION in $env:CYI_INSTALL_DIR"

# Example: create a default configuration the first time only (never overwrite the user's).
$config = Join-Path $env:CYI_CONFIG_DIR 'settings.json'
if (-not (Test-Path $config)) {
    New-Item -ItemType Directory -Force $env:CYI_CONFIG_DIR | Out-Null
    @{ start_with_windows = $options.options.start_with_windows } | ConvertTo-Json | Set-Content -Encoding utf8 $config
    Write-Host "default configuration written to $config"
}
exit 0
