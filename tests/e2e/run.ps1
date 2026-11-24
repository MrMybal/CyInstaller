# End-to-end test of cyinstall.exe, run in a sandbox (CYI_SANDBOX): nothing is written to the real
# user profile. The registry entries go to HKCU\Software\CyInstaller-Sandbox.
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
            $obj = $line | ConvertFrom-Json
            if ($obj.type -eq 'result') { $result = $obj }
        }
    }
    [pscustomobject]@{ Code = $code; Output = $output; Result = $result }
}

function Wait-Gone([string] $Path, [int] $Seconds = 10) {
    for ($i = 0; $i -lt $Seconds * 4; $i++) {
        if (-not (Test-Path -LiteralPath $Path)) { return $true }
        Start-Sleep -Milliseconds 250
    }
    return $false
}

# --- Setup -------------------------------------------------------------------------------------
if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
$sandbox = Join-Path $WorkDir 'sandbox'
New-Item -ItemType Directory -Force $sandbox | Out-Null
$env:CYI_SANDBOX = $sandbox
$regKey = 'HKCU:\Software\CyInstaller-Sandbox\HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\mrmybal.sample'
if (Test-Path $regKey) { Remove-Item $regKey -Recurse -Force }

$appId      = 'mrmybal.sample'
$installDir = Join-Path $sandbox 'LocalAppData\Programs\Sample App'
$configDir  = Join-Path $sandbox 'AppData\CyberAlien\Sample App'
$dataDir    = Join-Path $sandbox 'LocalAppData\CyberAlien\Sample App\data'
$cacheDir   = Join-Path $sandbox 'LocalAppData\CyberAlien\Sample App\cache'
$projects   = Join-Path $sandbox 'Documents\Sample App'
$stateDir   = Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId"
$startLink  = Join-Path $sandbox 'StartMenu\Sample App.lnk'
$deskLink   = Join-Path $sandbox 'Desktop\Sample App.lnk'

# Package: the sample app, a text file and a nested folder.
$pkg = Join-Path $WorkDir 'pkg'
New-Item -ItemType Directory -Force (Join-Path $pkg 'res\deep') | Out-Null
Copy-Item $SampleApp (Join-Path $pkg 'SampleApp.exe')
Set-Content (Join-Path $pkg 'readme.txt') 'hello'
Set-Content (Join-Path $pkg 'res\deep\data.bin') 'data'
$payload = Join-Path $WorkDir 'SampleApp-1.0.0-win-x64.zip'
Compress-Archive -Path (Join-Path $pkg '*') -DestinationPath $payload
$sha = (Get-FileHash $payload -Algorithm SHA256).Hash.ToLower()

# Broken package (no main executable).
$broken = Join-Path $WorkDir 'broken.zip'
Compress-Archive -Path (Join-Path $pkg 'readme.txt') -DestinationPath $broken

$manifest = Join-Path $WorkDir 'cyinstaller.json'
@'
{
  "schema_version": 1,
  "app": { "id": "mrmybal.sample", "name": "Sample App", "publisher": "CyberAlien" },
  "source": { "github": "MrMybal/Sample" },
  "platforms": { "windows": { "archs": ["x64", "arm64"], "main_executable": "SampleApp.exe" } },
  "paths": { "extra": [ { "path": "{options.projects_dir}", "category": "user_files" } ] },
  "options": [
    { "id": "projects_dir", "type": "path", "default": "{documents}/Sample App", "create": true },
    { "id": "port", "type": "int", "default": 8080, "min": 1024, "max": 65535 }
  ],
  "integration": {
    "shortcuts": [
      { "location": "start_menu", "name": "{app.name}", "target": "{install_dir}/SampleApp.exe" },
      { "location": "desktop", "name": "{app.name}", "target": "{install_dir}/SampleApp.exe", "option": "desktop_shortcut" }
    ]
  },
  "processes": { "close_strategy": "graceful", "graceful_timeout_s": 1 },
  "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
}
'@ | Set-Content -Encoding utf8 $manifest

$installArgs = @('--json', 'install', '--manifest', $manifest, '--payload', $payload, '--version', '1.0.0', '--sha256', $sha)

function Install-Sample {
    $r = Invoke-Cli $installArgs
    if ($r.Code -ne 0) { $r.Output | Write-Host }
    return $r
}

function Add-UserData {
    New-Item -ItemType Directory -Force $configDir, $dataDir, $cacheDir | Out-Null
    Set-Content (Join-Path $configDir 'settings.ini') 'theme=dark'
    Set-Content (Join-Path $dataDir 'db.sqlite') 'db'
    Set-Content (Join-Path $cacheDir 'thumb.bin') 'cache'
    Set-Content (Join-Path $projects 'project1.txt') 'my work'
}

# --- Tests -------------------------------------------------------------------------------------
Write-Host "manifest validate"
$r = Invoke-Cli @('--json', 'manifest', 'validate', $manifest)
Check ($r.Code -eq 0) "valid manifest accepted (code $($r.Code))"

Write-Host "install"
$r = Install-Sample
Check ($r.Code -eq 0) "install succeeds (code $($r.Code))"
Check (Test-Path (Join-Path $installDir 'SampleApp.exe')) "application files installed"
Check (Test-Path (Join-Path $installDir 'res\deep\data.bin')) "nested files installed"
Check (Test-Path (Join-Path $installDir '_cyinstall\cyinstall.exe')) "engine copied into _cyinstall"
Check (Test-Path (Join-Path $installDir '_cyinstall\cyinstaller.json')) "manifest copied into _cyinstall"
$appInstall = Get-Content (Join-Path $installDir '_cyinstall\app-install.json') -Raw | ConvertFrom-Json
Check ($appInstall.options.port -eq 8080) "app-install.json contains the options"
Check (Test-Path (Join-Path $stateDir 'receipt.json')) "receipt written"
Check (Test-Path $startLink) "start menu shortcut created"
Check (Test-Path $deskLink) "desktop shortcut created (built-in option)"
Check (Test-Path $projects) "option folder created"
Check (Test-Path $regKey) "uninstall entry registered"
if (Test-Path $regKey) {
    $entry = Get-ItemProperty $regKey
    Check ($entry.DisplayVersion -eq '1.0.0') "uninstall entry has the version"
    Check ($entry.UninstallString -like '*_cyinstall\cyinstall-ui.exe*uninstall --app mrmybal.sample*') "uninstall opens the interface of the engine copy"
    Check ($entry.QuietUninstallString -like '*_cyinstall\cyinstall.exe*uninstall --app mrmybal.sample*--yes --quiet*') "quiet uninstall uses the command line"
}
Check (-not (Test-Path "$installDir.cy-staging")) "no staging folder left"

$r = Install-Sample
Check ($r.Code -eq 18) "second install refused with ALREADY_INSTALLED (code $($r.Code))"

$r = Invoke-Cli @('--json', 'list')
Check ($r.Code -eq 0 -and ($r.Result.apps | Where-Object app_id -eq $appId)) "list shows the application"

$r = Invoke-Cli @('--json', 'info', '--app', $appId)
Check ($r.Code -eq 0 -and $r.Result.app.version -eq '1.0.0') "info shows the installed version"

Write-Host "running application blocks the uninstallation"
$proc = Start-Process -FilePath (Join-Path $installDir 'SampleApp.exe') -ArgumentList '--wait' -NoNewWindow -PassThru
Start-Sleep -Milliseconds 500
$r = Invoke-Cli @('--json', '--non-interactive', 'uninstall', '--app', $appId)
Check ($r.Code -eq 7) "uninstall refused with APP_RUNNING (code $($r.Code))"
Check (Test-Path (Join-Path $installDir 'SampleApp.exe')) "nothing removed while running"
Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
$proc.WaitForExit()

Write-Host "standard uninstall from the installed engine (relocation)"
Add-UserData
Set-Content (Join-Path $installDir 'user-plugin.dll') 'not from the package'
$installedCli = Join-Path $installDir '_cyinstall\cyinstall.exe'
$r = Invoke-Cli -Exe $installedCli -Arguments @('--json', 'uninstall', '--app', $appId, '--yes')
Check ($r.Code -eq 0) "uninstall succeeds (code $($r.Code))"
Check (-not (Test-Path (Join-Path $installDir 'SampleApp.exe'))) "application files removed"
Check (Wait-Gone (Join-Path $installDir '_cyinstall')) "engine copy removed after exit"
Check (Test-Path (Join-Path $installDir 'user-plugin.dll')) "unknown file in install folder kept (standard mode)"
Check (-not (Test-Path $startLink) -and -not (Test-Path $deskLink)) "shortcuts removed"
Check (-not (Test-Path $regKey)) "uninstall entry removed"
Check (-not (Test-Path (Join-Path $stateDir 'receipt.json'))) "receipt removed"
Check (Test-Path (Join-Path $configDir 'settings.ini')) "config kept"
Check (Test-Path (Join-Path $dataDir 'db.sqlite')) "data kept"
Check (-not (Test-Path $cacheDir)) "cache removed"
Check (Test-Path (Join-Path $projects 'project1.txt')) "user files kept"
Remove-Item (Join-Path $installDir 'user-plugin.dll')
$relocated = Get-ChildItem ([IO.Path]::GetTempPath()) -Directory -Filter 'cyinstall-*' -ErrorAction SilentlyContinue |
    Where-Object { $_.LastWriteTime -gt (Get-Date).AddMinutes(-2) }
$relocatedLeft = $relocated | Where-Object { -not (Wait-Gone $_.FullName 5) }
Check (-not $relocatedLeft) "temporary engine copy deleted"

Write-Host "clean uninstall keeping the configuration"
$r = Install-Sample
Check ($r.Code -eq 0) "reinstall succeeds (code $($r.Code))"
Add-UserData
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--keep', 'config', '--yes')
Check ($r.Code -eq 0) "clean uninstall succeeds (code $($r.Code))"
Check (Test-Path (Join-Path $configDir 'settings.ini')) "config kept"
Check (-not (Test-Path $dataDir)) "data removed"
Check (Test-Path (Join-Path $projects 'project1.txt')) "user files kept"

Write-Host "clean uninstall without confirmation is refused in non-interactive mode"
$r = Install-Sample
$r = Invoke-Cli @('--json', '--non-interactive', 'uninstall', '--app', $appId, '--clean')
Check ($r.Code -eq 2) "refused without --yes (code $($r.Code))"
Check (Test-Path (Join-Path $installDir 'SampleApp.exe')) "nothing removed"

Write-Host "full clean uninstall"
Add-UserData
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--include', 'user_files', '--yes')
Check ($r.Code -eq 0) "full clean uninstall succeeds (code $($r.Code))"
Check (Wait-Gone $installDir) "install folder removed"
Check (-not (Test-Path (Join-Path $sandbox 'AppData\CyberAlien'))) "config and empty publisher folder removed"
Check (-not (Test-Path (Join-Path $sandbox 'LocalAppData\CyberAlien'))) "data, cache, logs removed"
Check (-not (Test-Path $projects)) "user files removed (explicitly included)"
Check (-not (Test-Path $stateDir)) "local state removed"
Check (-not (Test-Path $regKey)) "uninstall entry removed"
Check (Test-Path (Join-Path $sandbox 'Documents')) "known folder Documents itself kept"

Write-Host "failed installs leave nothing behind"
$r = Invoke-Cli @('--json', 'install', '--manifest', $manifest, '--payload', $payload, '--version', '1.0.0', '--sha256', ('0' * 64))
Check ($r.Code -eq 4) "wrong checksum refused with INTEGRITY_FAILED (code $($r.Code))"
$r = Invoke-Cli @('--json', 'install', '--manifest', $manifest, '--payload', $broken, '--version', '1.0.0')
Check ($r.Code -eq 4) "package without main executable refused (code $($r.Code))"
Check (-not (Test-Path $installDir)) "no install folder"
Check (-not (Test-Path "$installDir.cy-staging")) "no staging folder"
Check (-not (Test-Path $regKey)) "no uninstall entry"
Check (-not (Test-Path (Join-Path $stateDir 'receipt.json'))) "no receipt"
$r = Invoke-Cli @('--json', 'install', '--manifest', $manifest, '--payload', $payload, '--version', 'one')
Check ($r.Code -eq 2) "invalid version refused (code $($r.Code))"

# --- Cleanup -----------------------------------------------------------------------------------
if (Test-Path 'HKCU:\Software\CyInstaller-Sandbox') { Remove-Item 'HKCU:\Software\CyInstaller-Sandbox' -Recurse -Force }
Remove-Item Env:\CYI_SANDBOX

if ($script:failures -gt 0) {
    Write-Host "$($script:failures) check(s) failed" -ForegroundColor Red
    exit 1
}
Write-Host "all checks passed" -ForegroundColor Green
exit 0
