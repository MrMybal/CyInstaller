# End-to-end test of the phase 3 features (signed releases, install --repo, check, update with
# --wait-pid/--relaunch, rollback, channels, skip, offline cache, engine protocol guard).
# Releases are read from a local folder (CYI_RELEASES_DIR, only honoured in a CYI_SANDBOX).
param(
    [Parameter(Mandatory)] [string] $Cli,
    [Parameter(Mandatory)] [string] $SampleApp,
    [Parameter(Mandatory)] [string] $WorkDir
)

$ErrorActionPreference = 'Stop'
$script:failures = 0

function Check([bool] $condition, [string] $message) {
    if ($condition) { Write-Host "  ok   $message" }
    else { Write-Host "  FAIL $message" -ForegroundColor Red; $script:failures++ }
}

function Invoke-Cli([string[]] $Arguments, [string] $Exe = $Cli) {
    $output = & $Exe @Arguments 2>&1 | ForEach-Object { "$_" }
    $code = $LASTEXITCODE
    $result = $null
    foreach ($line in $output) {
        if ($line.StartsWith('{')) {
            try { $obj = $line | ConvertFrom-Json; if ($obj.type -eq 'result') { $result = $obj } } catch {}
        }
    }
    if ($env:CYI_E2E_VERBOSE -and $code -ne 0) { $output | Write-Host }
    [pscustomobject]@{ Code = $code; Output = $output; Result = $result }
}

# --- Setup -------------------------------------------------------------------------------------
if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
$sandbox  = Join-Path $WorkDir 'sandbox'
$releases = Join-Path $WorkDir 'releases'
$repoDir  = Join-Path $releases 'MrMybal\Upd'
New-Item -ItemType Directory -Force $sandbox, $repoDir | Out-Null
$env:CYI_SANDBOX      = $sandbox
$env:CYI_RELEASES_DIR = $releases
Remove-Item Env:\CYI_TEST_FAIL -ErrorAction SilentlyContinue
if (Test-Path 'HKCU:\Software\CyInstaller-Sandbox') { Remove-Item 'HKCU:\Software\CyInstaller-Sandbox' -Recurse -Force }

$appId      = 'mrmybal.upd'
$installDir = Join-Path $sandbox 'LocalAppData\Programs\Upd App'
$previous   = "$installDir.cy-previous"
$stateDir   = Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId"
$marker     = Join-Path $sandbox 'hook-marker.txt'
$uninstKey  = "HKCU:\Software\CyInstaller-Sandbox\HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\$appId"

# Signing key.
$keys = Join-Path $WorkDir 'keys'
$r = Invoke-Cli @('--json', 'keygen', '--out', $keys)
Check ($r.Code -eq 0 -and $r.Result.public_key -like 'ed25519:*') "keygen creates a key pair"
$publicKey = $r.Result.public_key
$secretKey = Join-Path $keys 'publisher.key'
$r = Invoke-Cli @('--json', 'keygen', '--out', $keys)
Check ($r.Code -eq 2) "keygen refuses to overwrite an existing key"

$manifest = Join-Path $WorkDir 'cyinstaller.json'
@"
{
  "schema_version": 1,
  "app": { "id": "mrmybal.upd", "name": "Upd App", "publisher": "CyberAlien" },
  "source": { "github": "MrMybal/Upd" },
  "platforms": { "windows": { "archs": ["x64", "arm64"], "main_executable": "UpdApp.exe" } },
  "files": { "mutable": ["user-settings.json"] },
  "update": { "channels": ["stable", "beta"], "check_interval_hours": 24 },
  "integration": { "shortcuts": [ { "location": "start_menu", "name": "{app.name}", "target": "{install_dir}/UpdApp.exe" } ] },
  "hooks": {
    "pre_update":  { "run": "{install_dir}/hook.cmd", "args": ["{home}/../hook-marker.txt"] },
    "post_update": { "run": "{install_dir}/hook.cmd", "args": ["{home}/../hook-marker.txt"] }
  },
  "signing": { "publisher_key": "$publicKey" }
}
"@ | Set-Content -Encoding utf8 $manifest

$changelog = Join-Path $WorkDir 'CHANGELOG.md'
@'
# Changelog

## [1.3.0] - 2026-12-20
- Needs a newer engine.

## [1.2.0-beta.1] - 2026-12-10
<!-- cyinstaller: severity=optional -->
- Beta feature.

## [1.1.0] - 2026-11-24
<!-- cyinstaller: severity=recommended security=true -->
### Security
- Fixed a hole.

## [1.0.0] - 2026-10-01
- First release.
'@ | Set-Content -Encoding utf8 $changelog

$engineZip = Join-Path $WorkDir 'cyinstall-win-x64.zip'
$engineStage = Join-Path $WorkDir 'engine'
New-Item -ItemType Directory -Force $engineStage | Out-Null
Copy-Item $Cli (Join-Path $engineStage 'cyinstall.exe')
Compress-Archive -Path (Join-Path $engineStage '*') -DestinationPath $engineZip

@'
@echo off
if defined CYI_TEST_FAIL exit /b 1
echo %CYI_OPERATION%;%CYI_VERSION%;%CYI_PREVIOUS_VERSION%>> "%~1"
exit /b 0
'@ | Set-Content -Encoding ascii (Join-Path $WorkDir 'hook.cmd')

function New-Release([string] $Version, [hashtable] $Files) {
    $dir = Join-Path $repoDir "v$Version"
    $pkg = Join-Path $WorkDir "pkg-$Version"
    New-Item -ItemType Directory -Force $dir, $pkg | Out-Null
    Copy-Item $SampleApp (Join-Path $pkg 'UpdApp.exe')
    Copy-Item (Join-Path $WorkDir 'hook.cmd') (Join-Path $pkg 'hook.cmd')
    foreach ($k in $Files.Keys) { Set-Content (Join-Path $pkg $k) $Files[$k] }
    Compress-Archive -Path (Join-Path $pkg '*') -DestinationPath (Join-Path $dir "UpdApp-$Version-win-x64.zip")
    Copy-Item $manifest (Join-Path $dir 'cyinstaller.json')
    Copy-Item $engineZip (Join-Path $dir 'cyinstall-win-x64.zip')
    $r = Invoke-Cli @('--json', 'release-manifest', '--manifest', $manifest, '--changelog', $changelog, '--version', $Version, '--assets', $dir)
    if ($r.Code -ne 0) { $r.Output | Write-Host; throw "release-manifest failed for $Version" }
    $r = Invoke-Cli @('--json', 'sign', (Join-Path $dir 'update.json'), '--key', $secretKey)
    if ($r.Code -ne 0) { $r.Output | Write-Host; throw "sign failed for $Version" }
    return $dir
}

$v100 = New-Release '1.0.0' @{ 'readme.txt' = 'v1.0.0'; 'old.txt' = 'only in 1.0.0'; 'user-settings.json' = '{"default":true}' }
$v110 = New-Release '1.1.0' @{ 'readme.txt' = 'v1.1.0'; 'new.txt' = 'only in 1.1.0'; 'user-settings.json' = '{"default":true}' }
$null = New-Release '1.2.0-beta.1' @{ 'readme.txt' = 'v1.2.0-beta.1' }
$u = Get-Content (Join-Path $v110 'update.json') -Raw | ConvertFrom-Json
Check ($u.severity -eq 'recommended' -and $u.security -eq $true -and $u.assets.'win-x64'.engine.file -eq 'cyinstall-win-x64.zip') "release-manifest builds update.json from the CHANGELOG and the files"
Check (($u.changelog | ForEach-Object version) -join ',' -eq '1.1.0,1.0.0') "update.json history stops at the released version"

function Get-Receipt { Get-Content (Join-Path $stateDir 'receipt.json') -Raw | ConvertFrom-Json }

# --- install from the release ------------------------------------------------------------------
Write-Host "install --repo"
$r = Invoke-Cli @('--json', 'install', '--repo', 'MrMybal/Upd', '--version', '1.0.0')
Check ($r.Code -eq 0) "install from the release succeeds (code $($r.Code))"
Check ((Get-Receipt).version -eq '1.0.0' -and (Get-Receipt).publisher_key -eq $publicKey) "receipt records the version and the publisher key"
Check ((Get-Content (Join-Path $installDir 'readme.txt')) -eq 'v1.0.0') "files of 1.0.0 installed"

# --- check -------------------------------------------------------------------------------------
Write-Host "check"
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 100) "update available (code $($r.Code))"
Check ($r.Result.latest_version -eq '1.1.0' -and $r.Result.severity -eq 'recommended' -and $r.Result.security -eq $true) "latest stable version, severity and security reported"
Check ((($r.Result.changelog | ForEach-Object version) -join ',') -eq '1.1.0' -and -not $r.Result.mandatory) "only the missed versions are in the changelog"

$signed = Get-Content (Join-Path $v110 'update.json') -Raw
($signed -replace '"recommended"', '"optional"') | Set-Content -NoNewline (Join-Path $v110 'update.json')
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 4) "a modified update.json is rejected (code $($r.Code))"
$signed | Set-Content -NoNewline (Join-Path $v110 'update.json')
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 100) "the original update.json is accepted again (code $($r.Code))"

# --- download, then apply from the application -------------------------------------------------
Write-Host "update from the application"
$r = Invoke-Cli @('--json', 'update', '--app', $appId, '--download-only')
Check ($r.Code -eq 102) "download-only prepares the update (code $($r.Code))"
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 102 -and $r.Result.status -eq 'update_ready') "check reports the update as ready (code $($r.Code))"

Set-Content (Join-Path $installDir 'user-settings.json') '{"user":true}'
Set-Content (Join-Path $installDir 'extra.txt') 'user file'
$app = Start-Process -FilePath (Join-Path $installDir 'UpdApp.exe') -ArgumentList '--wait' -PassThru -WindowStyle Hidden
$out = Join-Path $WorkDir 'update-out.txt'
$updater = Start-Process -FilePath (Join-Path $installDir '_cyinstall\cyinstall.exe') -PassThru -NoNewWindow `
    -ArgumentList @('--json', 'update', '--app', $appId, '--apply', '--wait-pid', "$($app.Id)", '--relaunch', '--relaunch-args', '--wait') `
    -RedirectStandardOutput $out
$null = $updater.Handle
Start-Sleep -Seconds 2
Check (-not $updater.HasExited) "the updater waits for the application to exit"
Stop-Process -Id $app.Id -Force
$updater.WaitForExit()
Check ($updater.ExitCode -eq 0) "update applied (code $($updater.ExitCode))"
if ($updater.ExitCode -ne 0) { Get-Content $out | Write-Host }

$receipt = Get-Receipt
Check ($receipt.version -eq '1.1.0' -and $receipt.previous_version -eq '1.0.0') "receipt: 1.1.0, previous 1.0.0"
Check ((Get-Content (Join-Path $installDir 'readme.txt')) -eq 'v1.1.0') "files replaced"
Check ((Test-Path (Join-Path $installDir 'new.txt')) -and -not (Test-Path (Join-Path $installDir 'old.txt'))) "new file added, removed file gone"
Check ((Get-Content (Join-Path $installDir 'user-settings.json')) -eq '{"user":true}') "mutable file kept"
Check (Test-Path (Join-Path $installDir 'extra.txt')) "file added by the user kept"
Check (Test-Path (Join-Path $previous '_receipt.json')) "previous version kept for rollback"
Check ((Get-Content $marker) -contains 'update;1.0.0;' -and (Get-Content $marker) -contains 'update;1.1.0;1.0.0') "pre_update and post_update hooks ran"
Check ((Get-ItemProperty $uninstKey).DisplayVersion -eq '1.1.0') "Apps & features shows 1.1.0"
Check ((Get-Content (Join-Path $installDir '_cyinstall\app-install.json') -Raw | ConvertFrom-Json).version -eq '1.1.0') "app-install.json updated"
Start-Sleep -Seconds 1
$relaunched = Get-CimInstance Win32_Process -Filter "Name='UpdApp.exe'" | Where-Object { $_.CommandLine -like '*--cy-updated-from*1.0.0*--wait*' }
Check ($null -ne $relaunched) "application restarted with --cy-updated-from 1.0.0"
$relaunched | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "updated installation verifies OK (code $($r.Code))"
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 0 -and $r.Result.status -eq 'up_to_date') "check: up to date (code $($r.Code))"

# --- rollback ----------------------------------------------------------------------------------
Write-Host "rollback"
$r = Invoke-Cli @('--json', 'rollback', '--app', $appId)
Check ($r.Code -eq 0) "rollback succeeds (code $($r.Code))"
Start-Sleep -Seconds 4
Check ((Get-Receipt).version -eq '1.0.0') "receipt back to 1.0.0"
Check ((Get-Content (Join-Path $installDir 'readme.txt')) -eq 'v1.0.0' -and (Test-Path (Join-Path $installDir 'old.txt')) -and -not (Test-Path (Join-Path $installDir 'new.txt'))) "files of 1.0.0 restored"
Check ((Get-Content (Join-Path $installDir 'user-settings.json')) -eq '{"user":true}') "mutable file still kept"
Check (-not (Test-Path $previous) -and -not (Test-Path "$installDir.cy-rollback")) "rollback folders removed"
Check ((Get-ItemProperty $uninstKey).DisplayVersion -eq '1.0.0') "Apps & features shows 1.0.0"
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "rolled back installation verifies OK (code $($r.Code))"
$r = Invoke-Cli @('--json', 'rollback', '--app', $appId)
Check ($r.Code -eq 2) "a second rollback is refused (code $($r.Code))"

# --- failed update -----------------------------------------------------------------------------
Write-Host "failed update"
$env:CYI_TEST_FAIL = '1'
$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Remove-Item Env:\CYI_TEST_FAIL
Check ($r.Code -eq 15) "failing hook stops the update (code $($r.Code))"
Check ((Get-Receipt).version -eq '1.0.0' -and (Get-Content (Join-Path $installDir 'readme.txt')) -eq 'v1.0.0') "still on 1.0.0"
Check (-not (Test-Path $previous)) "no half-made rollback point"
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "installation consistent after the failed update (code $($r.Code))"

$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.1.0') "direct update to 1.1.0 (code $($r.Code))"

# --- channels and skip -------------------------------------------------------------------------
Write-Host "channels"
$r = Invoke-Cli @('--json', 'config', '--app', $appId, 'set', 'channel', 'beta')
Check ($r.Code -eq 0) "switch to the beta channel"
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 100 -and $r.Result.latest_version -eq '1.2.0-beta.1') "beta channel offers 1.2.0-beta.1 (code $($r.Code))"
$r = Invoke-Cli @('--json', 'skip', '--app', $appId, '--version', '1.2.0-beta.1')
Check ($r.Code -eq 0) "skip a version"
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 0 -and $r.Result.status -eq 'skipped') "skipped version not offered (code $($r.Code))"
$null = Invoke-Cli @('--json', 'config', '--app', $appId, 'set', 'skipped_versions', '')
$r = Invoke-Cli @('--json', 'config', '--app', $appId, 'set', 'channel', 'nightly')
Check ($r.Code -eq 2) "unknown channel refused"
$null = Invoke-Cli @('--json', 'config', '--app', $appId, 'set', 'channel', 'stable')

# --- offline -----------------------------------------------------------------------------------
Write-Host "offline"
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Rename-Item $releases "$releases-off"
$r = Invoke-Cli @('--json', 'check', '--app', $appId, '--auto')
Check ($r.Code -eq 0 -and $r.Result.cached -eq $true) "--auto within the interval uses the cache (code $($r.Code))"
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 0 -and $r.Result.offline -eq $true) "without network, check answers from the cache (code $($r.Code))"
Rename-Item "$releases-off" $releases

# --- engine protocol guard ---------------------------------------------------------------------
Write-Host "engine protocol"
$v130 = New-Release '1.3.0' @{ 'readme.txt' = 'v1.3.0' }
$doc = Get-Content (Join-Path $v130 'update.json') -Raw | ConvertFrom-Json
$doc.engine.min_protocol = 99
$doc | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 (Join-Path $v130 'update.json')
$null = Invoke-Cli @('--json', 'sign', (Join-Path $v130 'update.json'), '--key', $secretKey)
$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 14) "a release needing a newer engine is delegated, then refused (code $($r.Code))"
Check ((Get-Receipt).version -eq '1.1.0') "still on 1.1.0"

# --- uninstall ---------------------------------------------------------------------------------
Write-Host "uninstall"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--yes')
Check ($r.Code -eq 0) "clean uninstall (code $($r.Code))"
Start-Sleep -Seconds 4
Check (-not (Test-Path $installDir) -and -not (Test-Path $previous)) "install folder and previous version removed"

Get-CimInstance Win32_Process -Filter "Name='UpdApp.exe'" -ErrorAction SilentlyContinue | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
if (Test-Path 'HKCU:\Software\CyInstaller-Sandbox') { Remove-Item 'HKCU:\Software\CyInstaller-Sandbox' -Recurse -Force }
Remove-Item Env:\CYI_SANDBOX, Env:\CYI_RELEASES_DIR

if ($script:failures -gt 0) {
    Write-Host "$($script:failures) check(s) failed" -ForegroundColor Red
    exit 1
}
Write-Host "all checks passed" -ForegroundColor Green
exit 0
