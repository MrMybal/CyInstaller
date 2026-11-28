# End-to-end test of the phase 4 features (prerequisites), run in a sandbox (CYI_SANDBOX).
# The test prerequisites are small .cmd installers that write a registry value; the "administrator"
# one goes through the elevated plan, run without UAC thanks to CYI_TEST_NO_ELEVATION (sandbox only).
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

function Invoke-Cli([string[]] $Arguments) {
    $output = & $Cli @Arguments 2>&1 | ForEach-Object { "$_" }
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
$sandbox = Join-Path $WorkDir 'sandbox'
New-Item -ItemType Directory -Force $sandbox | Out-Null
$env:CYI_SANDBOX = $sandbox
$env:CYI_TEST_NO_ELEVATION = '1'
$sbReg = 'HKCU:\Software\CyInstaller-Sandbox'
if (Test-Path $sbReg) { Remove-Item $sbReg -Recurse -Force }

$appId      = 'mrmybal.pre'
$installDir = Join-Path $sandbox 'LocalAppData\Programs\Pre App'
$toolKey    = "$sbReg\HKCU\Software\CyiTestTool"
$adminKey   = "$sbReg\HKCU\Software\CyiAdminTool"
$optKey     = "$sbReg\HKCU\Software\CyiOptional"

# Prerequisite "installers".
$pre = Join-Path $WorkDir 'prereqs'
New-Item -ItemType Directory -Force $pre | Out-Null
function New-Installer([string] $Name, [string] $Key, [string] $Version, [int] $ExitCode) {
    $file = Join-Path $pre $Name
    @"
@echo off
reg add "HKCU\Software\CyInstaller-Sandbox\HKCU\Software\$Key" /v Version /d $Version /f >nul
echo installed $Key %*>> "%~dp0installed.log"
exit /b $ExitCode
"@ | Set-Content -Encoding ascii $file
    return $file
}
$tool  = New-Installer 'tool-setup.cmd' 'CyiTestTool' '2.1.0' 0
$admin = New-Installer 'admin-setup.cmd' 'CyiAdminTool' '5.0' 3010
$opt   = New-Installer 'optional-setup.cmd' 'CyiOptional' '1.0' 0
function Sha([string] $f) { (Get-FileHash $f -Algorithm SHA256).Hash.ToLower() }
function Url([string] $f) { 'file:///' + ($f -replace '\\', '/') }

function Definition([string] $Name, [string] $Key, [string] $File, [bool] $Admin, [string] $Sha) {
    [ordered]@{
        name    = $Name
        detect  = @(@{ type = 'registry'; key = "HKCU/Software/$Key"; value = 'Version' })
        source  = @{ type = 'url'; url = (Url $File) }
        verify  = @{ sha256 = $Sha }
        install = @{ args_silent = @('/quiet'); requires_admin = $Admin }
    }
}

$manifestDoc = [ordered]@{
    schema_version = 1
    app = @{ id = $appId; name = 'Pre App'; publisher = 'CyberAlien' }
    source = @{ github = 'MrMybal/Pre' }
    platforms = @{ windows = @{ archs = @('x64', 'arm64'); main_executable = 'PreApp.exe' } }
    prerequisites = @(
        [ordered]@{ id = 'test-tool'; min_version = '2.0'; definition = (Definition 'Test tool' 'CyiTestTool' $tool $false (Sha $tool)) },
        [ordered]@{ id = 'test-admin'; definition = (Definition 'Admin tool' 'CyiAdminTool' $admin $true (Sha $admin)) },
        [ordered]@{ id = 'test-optional'; required = $false; reason = 'Nice to have';
                    definition = (Definition 'Optional tool' 'CyiOptional' $opt $false (Sha $opt)) }
    )
    signing = @{ publisher_key = 'ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=' }
}
$manifest = Join-Path $WorkDir 'cyinstaller.json'
$manifestDoc | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 $manifest

$pkg = Join-Path $WorkDir 'pkg'
New-Item -ItemType Directory -Force $pkg | Out-Null
Copy-Item $SampleApp (Join-Path $pkg 'PreApp.exe')
$payload = Join-Path $WorkDir 'PreApp-1.0.0-win-x64.zip'
Compress-Archive -Path (Join-Path $pkg '*') -DestinationPath $payload
$installArgs = @('--json', 'install', '--manifest', $manifest, '--payload', $payload, '--version', '1.0.0')

function Get-Receipt { Get-Content (Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId\receipt.json") -Raw | ConvertFrom-Json }

# --- check -------------------------------------------------------------------------------------
Write-Host "prereq check"
$r = Invoke-Cli @('--json', 'prereq', 'check', '--manifest', $manifest)
Check ($r.Code -eq 8) "missing prerequisites reported (code $($r.Code))"
Check (($r.Result.prerequisites | Where-Object state -eq 'missing').Count -eq 3) "the three prerequisites are missing"

New-Item -Force $toolKey | Out-Null
Set-ItemProperty $toolKey -Name Version -Value '1.5'
$r = Invoke-Cli @('--json', 'prereq', 'check', '--manifest', $manifest)
Check ((($r.Result.prerequisites | Where-Object id -eq 'test-tool').state) -eq 'too_old') "an older version is reported as too old"

# --- install -----------------------------------------------------------------------------------
Write-Host "install"
$r = Invoke-Cli $installArgs
Check ($r.Code -eq 8) "silent install without --install-prereqs refused with PREREQ_MISSING (code $($r.Code))"
Check (-not (Test-Path $installDir)) "application not installed"

$r = Invoke-Cli ($installArgs + '--install-prereqs')
Check ($r.Code -eq 101) "install with --install-prereqs: success, restart required (code $($r.Code))"
Check ((Get-ItemProperty $toolKey).Version -eq '2.1.0') "too old prerequisite upgraded"
Check ((Get-ItemProperty $adminKey -ErrorAction SilentlyContinue).Version -eq '5.0') "administrator prerequisite installed through the elevated plan"
Check (-not (Test-Path $optKey)) "optional prerequisite not installed without --install-optional-prereqs"
# The installers run from their verified copy in the download cache.
$logs = Get-ChildItem (Join-Path $sandbox 'LocalAppData\CyInstaller\cache\prereqs') -Recurse -Filter 'installed.log'
Check ($logs.Count -eq 2 -and ($logs | Get-Content) -match '/quiet') "installers ran from the cache with their silent arguments"
Check (Test-Path (Join-Path $installDir 'PreApp.exe')) "application installed"
$recs = (Get-Receipt).prerequisites
Check ((($recs | Where-Object id -eq 'test-tool').installed_by_cyinstaller) -eq $true -and (($recs | Where-Object id -eq 'test-optional').state) -eq 'missing') "receipt records the prerequisites"

$r = Invoke-Cli @('--json', 'prereq', 'check', '--app', $appId)
Check ($r.Code -eq 0) "all required prerequisites present (code $($r.Code))"

# --- verify / repair ---------------------------------------------------------------------------
Write-Host "verify and repair"
Remove-Item $toolKey -Recurse
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 13 -and $r.Result.prerequisites_missing.Count -eq 1) "verify reports the missing prerequisite (code $($r.Code))"
$r = Invoke-Cli @('--json', 'repair', '--app', $appId)
Check ($r.Code -eq 8) "silent repair needs --install-prereqs (code $($r.Code))"
$r = Invoke-Cli @('--json', 'repair', '--app', $appId, '--install-prereqs')
Check ($r.Code -eq 0) "repair reinstalls it (code $($r.Code))"
Check ((Get-ItemProperty $toolKey -ErrorAction SilentlyContinue).Version -eq '2.1.0') "prerequisite back"
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "verify OK (code $($r.Code))"

$r = Invoke-Cli @('--json', 'prereq', 'install', '--app', $appId, '--optional')
Check ($r.Code -eq 0 -and (Test-Path $optKey)) "prereq install --optional adds the optional one (code $($r.Code))"

# --- integrity ---------------------------------------------------------------------------------
Write-Host "integrity"
Remove-Item $toolKey -Recurse
$bad = $manifestDoc | ConvertTo-Json -Depth 10 | ConvertFrom-Json
$bad.prerequisites[0].definition.verify.sha256 = ('0' * 64)
$badManifest = Join-Path $WorkDir 'bad.json'
$bad | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 $badManifest
$r = Invoke-Cli @('--json', 'prereq', 'install', '--manifest', $badManifest)
Check ($r.Code -eq 8) "an installer with the wrong checksum is not run (code $($r.Code))"
Check (-not (Test-Path $toolKey)) "nothing was installed"
$null = Invoke-Cli @('--json', 'prereq', 'install', '--app', $appId)

# --- uninstall ---------------------------------------------------------------------------------
Write-Host "uninstall"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--yes')
Check ($r.Code -eq 0) "clean uninstall (code $($r.Code))"
Check ((Test-Path $toolKey) -and (Test-Path $adminKey)) "prerequisites are never uninstalled"

# --- restart before the installation goes on ---------------------------------------------------
Write-Host "restart before continuing"
$rebootId  = 'mrmybal.reboot'
$rebootKey = "$sbReg\HKCU\Software\CyiRebootTool"
$runOnce   = "$sbReg\HKCU\Software\Microsoft\Windows\CurrentVersion\RunOnce"
$entry     = "CyInstaller $rebootId"
$rebootSetup = New-Installer 'reboot-setup.cmd' 'CyiRebootTool' '1.0' 0
$def = Definition 'Reboot tool' 'CyiRebootTool' $rebootSetup $false (Sha $rebootSetup)
$def.install.reboot_before_continue = $true
$rebootManifest = Join-Path $WorkDir 'reboot.json'
[ordered]@{
    schema_version = 1
    app = @{ id = $rebootId; name = 'Reboot App'; publisher = 'CyberAlien' }
    source = @{ github = 'MrMybal/Reboot' }
    platforms = @{ windows = @{ archs = @('x64', 'arm64'); main_executable = 'PreApp.exe' } }
    prerequisites = @([ordered]@{ id = 'reboot-tool'; definition = $def })
    signing = @{ publisher_key = 'ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=' }
} | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 $rebootManifest
$rebootDir = Join-Path $sandbox 'LocalAppData\Programs\Reboot App'
$r = Invoke-Cli @('--json', 'install', '--manifest', $rebootManifest, '--payload', $payload, '--version', '1.0.0', '--install-prereqs')
Check ($r.Code -eq 101 -and $r.Result.installed -eq $false -and -not (Test-Path $rebootDir)) "stops after the prerequisite that needs a restart (code $($r.Code))"
Check ($r.Result.resumes_after_restart -eq $true -and $r.Result.message -like '*goes on by itself*') "says the installation goes on by itself after the restart"
$command = (Get-ItemProperty $runOnce -ErrorAction SilentlyContinue).$entry
# The paths of this test make the command longer than RunOnce accepts: a script that deletes itself.
$script = Join-Path $sandbox 'LocalAppData\CyInstaller\resume\CyInstaller-mrmybal.reboot.cmd'
Check ($command.Length -le 259 -and $command -like '*cmd.exe* /d /s /c ""*""' -and (Test-Path $script)) "a long command goes through a script: $command"
Check ((Get-Content $script -Raw) -like "*cyinstall.exe*--install-prereqs --after-restart*") "the script runs the same command, marked --after-restart"
# The sign-in after the restart: Windows deletes the RunOnce value, then runs it.
Remove-ItemProperty $runOnce -Name $entry
cmd /d /s /c "$command" | Out-Null
$receipt = Join-Path $sandbox "LocalAppData\CyInstaller\apps\$rebootId\receipt.json"
for ($i = 0; $i -lt 120 -and -not (Test-Path $receipt); $i++) { Start-Sleep -Milliseconds 500 }   # started by `start`
Start-Sleep -Seconds 1
Check ((Test-Path (Join-Path $rebootDir 'PreApp.exe')) -and (Test-Path $receipt)) "the run at sign-in installs the application"
Check (-not (Test-Path $script)) "the script deleted itself"
$null = Invoke-Cli @('--json', 'uninstall', '--app', $rebootId, '--yes')

# Still a restart to do after the resumed run (detection that never sees it): no endless loop.
Remove-Item $rebootKey -Recurse
$r = Invoke-Cli @('--json', 'install', '--manifest', $rebootManifest, '--payload', $payload, '--version', '1.0.0', '--install-prereqs', '--after-restart')
Check ($r.Code -eq 101 -and $r.Result.resumes_after_restart -eq $false) "a resumed run that needs a restart again asks it by hand (code $($r.Code))"
Check (-not ((Get-ItemProperty $runOnce -ErrorAction SilentlyContinue).PSObject.Properties.Name -contains $entry)) "... without a new RunOnce entry"
# Installed by hand before the restart: the entry is withdrawn.
Remove-Item $rebootKey -Recurse
$r = Invoke-Cli @('--json', 'install', '--manifest', $rebootManifest, '--payload', $payload, '--version', '1.0.0', '--install-prereqs')
$r = Invoke-Cli @('--json', 'install', '--manifest', $rebootManifest, '--payload', $payload, '--version', '1.0.0', '--install-prereqs')
Check ($r.Code -eq 0 -and -not ((Get-ItemProperty $runOnce -ErrorAction SilentlyContinue).PSObject.Properties.Name -contains $entry)) "an installation done by hand withdraws the RunOnce entry (code $($r.Code))"
$null = Invoke-Cli @('--json', 'uninstall', '--app', $rebootId, '--yes')

# --- real catalog, read-only, outside the sandbox ----------------------------------------------
Write-Host "catalog detection on this machine (read-only)"
Remove-Item Env:\CYI_SANDBOX, Env:\CYI_TEST_NO_ELEVATION
$real = Join-Path $WorkDir 'real.json'
@'
{
  "schema_version": 1,
  "app": { "id": "mrmybal.real", "name": "Real", "publisher": "CyberAlien" },
  "source": { "github": "MrMybal/Real" },
  "platforms": { "windows": { "main_executable": "Real.exe" } },
  "prerequisites": [
    { "id": "vcredist-2015-2022", "min_version": "14.0" },
    { "id": "git", "min_version": "2.0", "required": false },
    { "id": "dotnet-desktop-runtime", "min_version": "8.0", "required": false },
    { "id": "webview2", "required": false }
  ],
  "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
}
'@ | Set-Content -Encoding utf8 $real
$r = Invoke-Cli @('--json', 'prereq', 'check', '--manifest', $real)
Check ($r.Code -in 0, 8 -and $r.Result.prerequisites.Count -eq 4) "catalog prerequisites detected (code $($r.Code))"
$vc = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64' -ErrorAction SilentlyContinue
$vcItem = $r.Result.prerequisites | Where-Object id -eq 'vcredist-2015-2022'
Check (($vcItem.state -eq 'present') -eq ($null -ne $vc)) "VC++ runtime state matches the registry ($($vcItem.state) $($vcItem.found_version))"
if (Get-Command git -ErrorAction SilentlyContinue) {
    Check ((($r.Result.prerequisites | Where-Object id -eq 'git').state) -eq 'present') "Git detected"
}
$r.Result.prerequisites | ForEach-Object { Write-Host ("       {0,-24} {1,-8} {2}" -f $_.id, $_.state, $_.found_version) }

if (Test-Path $sbReg) { Remove-Item $sbReg -Recurse -Force }

if ($script:failures -gt 0) {
    Write-Host "$($script:failures) check(s) failed" -ForegroundColor Red
    exit 1
}
Write-Host "all checks passed" -ForegroundColor Green
exit 0
