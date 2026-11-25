# End-to-end test of the phase 7 features: startup confirmation (`startup` / `confirm`, rollback
# window), downgrades (--allow-downgrade, older setup) and key rotation. Run in a sandbox
# (CYI_SANDBOX), releases built by `cyinstall release` in a local folder (CYI_RELEASES_DIR).
param(
    [Parameter(Mandatory)] [string] $Cli,
    [Parameter(Mandatory)] [string] $ClientApp,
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
    [pscustomobject]@{ Code = $code; Output = ($output -join "`n"); Result = $result }
}

function Wait-Gui {   # the interface relocates itself out of the installation: wait for every copy
    $deadline = (Get-Date).AddSeconds(90)
    Start-Sleep -Milliseconds 500
    while ((Get-Process cyinstall-ui -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 300 }
}

# --- Setup -------------------------------------------------------------------------------------
if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
$sandbox  = Join-Path $WorkDir 'sandbox'
$releases = Join-Path $WorkDir 'releases'
$repoDir  = Join-Path $releases 'MrMybal\Steady'
$repo     = Join-Path $WorkDir 'repo'
$cyDir    = Join-Path $repo '.cyinstaller'
New-Item -ItemType Directory -Force $sandbox, $repoDir, $cyDir | Out-Null
$env:CYI_SANDBOX      = $sandbox
$env:CYI_RELEASES_DIR = $releases
$env:CYI_TEST_NO_ELEVATION = '1'
$sbReg = 'HKCU:\Software\CyInstaller-Sandbox'
if (Test-Path $sbReg) { Remove-Item $sbReg -Recurse -Force }

$appId      = 'mrmybal.steady'
$installDir = Join-Path $sandbox 'LocalAppData\Programs\Steady'
$stateDir   = Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId"
$engine     = Join-Path $installDir '_cyinstall\cyinstall.exe'
$engineUi   = Join-Path $installDir '_cyinstall\cyinstall-ui.exe'
$shots      = Join-Path $WorkDir 'shots'

$keys = Join-Path $WorkDir 'keys'
$publicKey = (Invoke-Cli @('--json', 'keygen', '--out', $keys)).Result.public_key
$secretKey = Join-Path $keys 'publisher.key'

function Write-Manifest([string] $Key) {
    @"
{
  "schema_version": 1,
  "app": { "id": "$appId", "name": "Steady", "publisher": "CyberAlien" },
  "source": { "github": "MrMybal/Steady" },
  "platforms": { "windows": { "archs": ["x64"], "main_executable": "ClientApp.exe" } },
  "install": { "scopes": ["user", "machine"] },
  "update": { "confirm_startup": true, "confirm_attempts": 2 },
  "signing": { "publisher_key": "$Key" }
}
"@ | Set-Content -Encoding utf8 (Join-Path $cyDir 'cyinstaller.json')
}
Write-Manifest $publicKey
$manifest  = Join-Path $cyDir 'cyinstaller.json'
$changelog = Join-Path $repo 'CHANGELOG.md'
@'
# Changelog

## [1.3.0] - 2026-11-27
- Signed with the second key only.

## [1.2.0] - 2026-11-26
- Signed with a new key (rotation).

## [1.1.0] - 2026-11-25
- Must confirm its startup.

## [1.0.0] - 2026-11-24
- First release.
'@ | Set-Content -Encoding utf8 $changelog

function New-Release([string] $Version, [string[]] $Extra = @()) {
    $build = Join-Path $WorkDir "build-$Version"
    New-Item -ItemType Directory -Force $build | Out-Null
    Copy-Item $ClientApp (Join-Path $build 'ClientApp.exe')
    Set-Content (Join-Path $build 'readme.txt') "v$Version"
    $out = Join-Path $repoDir "v$Version"
    $r = Invoke-Cli (@('--json', 'release', '--manifest', $manifest, '--changelog', $changelog, '--app-dir', $build,
                       '--version', $Version, '--out', $out, '--no-websetup') + $Extra)
    if ($r.Code -ne 0) { Write-Host $r.Output; throw "release $Version failed" }
    return $out
}
$v100 = New-Release '1.0.0' @('--key', $secretKey)
$v110 = New-Release '1.1.0' @('--key', $secretKey, '--previous', (Join-Path $repoDir 'v1.0.0\update.json'))
function Get-Receipt { Get-Content (Join-Path $stateDir 'receipt.json') -Raw | ConvertFrom-Json }

$p = Start-Process -FilePath (Join-Path $v100 'Steady-1.0.0-win-x64-setup.exe') -ArgumentList '--silent' -PassThru -Wait
Check ($p.ExitCode -eq 0 -and (Get-Receipt).version -eq '1.0.0') "1.0.0 installed by its setup (code $($p.ExitCode))"

# --- startup confirmation ----------------------------------------------------------------------
Write-Host "startup confirmation"
$r = Invoke-Cli @('--json', 'startup') $engine
Check ($r.Code -eq 0 -and $r.Result.status -eq 'ok') "nothing to confirm after an installation"
$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.1.0') "updated to 1.1.0 (code $($r.Code))"
$pending = Get-Content (Join-Path $stateDir 'startup.json') -Raw | ConvertFrom-Json
Check ($pending.version -eq '1.1.0' -and $pending.previous_version -eq '1.0.0' -and $pending.max_launches -eq 2) "the update waits for a startup confirmation"

$client = Join-Path $installDir 'ClientApp.exe'
$x = & $client --startup; $xc = $LASTEXITCODE
Check ($xc -eq 0 -and "$x" -match 'window=0') "launch 1: the client goes on ($x)"
$r = Invoke-Cli @('--json', 'startup') $engine
Check ($r.Code -eq 0 -and $r.Result.status -eq 'pending' -and $r.Result.launches -eq 2) "launch 2: still pending (code $($r.Code))"
$r = Invoke-Cli @('--json', 'startup') $engine
Check ($r.Code -eq 103 -and $r.Result.status -eq 'rollback_suggested' -and $r.Result.previous_version -eq '1.0.0') "launch 3: rollback suggested (code $($r.Code))"

$p = Start-Process -FilePath $engineUi -ArgumentList @('startup', '--lang', 'fr', '--capture-dir', (Join-Path $shots 'rollback')) -PassThru -Wait
Wait-Gui
Check ((Get-Receipt).version -eq '1.0.0') "the window went back to 1.0.0"
Check (-not (Test-Path (Join-Path $stateDir 'startup.json'))) "no confirmation pending anymore"
Check (@(Get-ChildItem (Join-Path $shots 'rollback') -Filter '*Startup*.png' -ErrorAction SilentlyContinue).Count -ge 1 -or
       @(Get-ChildItem (Join-Path $shots 'rollback') -Filter '*.png' -ErrorAction SilentlyContinue).Count -ge 2) "the startup window was drawn"

$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.1.0') "updated to 1.1.0 again"
$x = & $client --confirm
Check ("$x" -match 'status=confirmed') "the application confirms its startup ($x)"
$r = Invoke-Cli @('--json', 'startup') $engine
Check ($r.Code -eq 0 -and $r.Result.status -eq 'ok') "confirmed: nothing suggested anymore"
$p = Start-Process -FilePath $engineUi -ArgumentList @('startup', '--capture-dir', (Join-Path $shots 'none')) -PassThru -Wait
Check ($p.ExitCode -eq 0 -and -not (Test-Path (Join-Path $shots 'none'))) "the window does not open without a suggestion"

# --- downgrade ---------------------------------------------------------------------------------
Write-Host "downgrade"
$r = Invoke-Cli @('--json', 'update', '--app', $appId, '--version', '1.0.0')
Check ($r.Code -eq 2 -and (Get-Receipt).version -eq '1.1.0') "an older version is refused without --allow-downgrade (code $($r.Code))"
$r = Invoke-Cli @('--json', 'update', '--app', $appId, '--version', '1.0.0', '--allow-downgrade')
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.0.0' -and (Get-Content (Join-Path $installDir 'readme.txt')) -eq 'v1.0.0') "--allow-downgrade installs 1.0.0 (code $($r.Code))"
$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.1.0') "back to 1.1.0"
$p = Start-Process -FilePath (Join-Path $v100 'Steady-1.0.0-win-x64-setup.exe') -ArgumentList @('--capture-dir', (Join-Path $shots 'older-setup'), '--choice', 'upgrade') -PassThru -Wait
Wait-Gui
Check ((Get-Receipt).version -eq '1.0.0') "the older setup installs its version when chosen (code $($p.ExitCode))"
$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.1.0') "and updates normally afterwards"
Invoke-Cli @('--json', 'confirm', '--app', $appId) | Out-Null

# --- key rotation ------------------------------------------------------------------------------
Write-Host "key rotation"
$keys2 = Join-Path $WorkDir 'keys2'
$publicKey2 = (Invoke-Cli @('--json', 'keygen', '--out', $keys2)).Result.public_key
$secretKey2 = Join-Path $keys2 'publisher.key'
Write-Manifest $publicKey2
$prev110 = Join-Path $v110 'update.json'
$r = Invoke-Cli @('--json', 'release', '--manifest', $manifest, '--changelog', $changelog, '--app-dir', (Join-Path $WorkDir 'build-1.1.0'),
                  '--version', '1.2.0', '--out', (Join-Path $WorkDir 'refused'), '--key', $secretKey2, '--previous', $prev110)
Check ($r.Code -eq 4 -and $r.Result.message -match 'rotate-from') "a new key without --rotate-from is refused (code $($r.Code))"
$v120 = New-Release '1.2.0' @('--key', $secretKey2, '--previous', $prev110, '--rotate-from', $secretKey)
$u120 = Get-Content (Join-Path $v120 'update.json') -Raw | ConvertFrom-Json
Check (@($u120.key_rotations).Count -eq 1 -and $u120.key_rotations[0].from -eq $publicKey -and $u120.key_rotations[0].to -eq $publicKey2) "1.2.0 carries the rotation old key -> new key"
$v130 = New-Release '1.3.0' @('--key', $secretKey2, '--previous', (Join-Path $v120 'update.json'))
$u130 = Get-Content (Join-Path $v130 'update.json') -Raw | ConvertFrom-Json
Check (@($u130.key_rotations).Count -eq 1) "1.3.0 keeps the chain without --rotate-from"

$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 100 -and $r.Result.latest_version -eq '1.3.0') "an installation trusting the old key accepts 1.3.0 through the chain (code $($r.Code))"
$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.3.0') "update 1.1.0 -> 1.3.0, skipping the rotating release (code $($r.Code))"
Check ((Get-Receipt).publisher_key -eq $publicKey2) "the receipt now trusts the new key"
Invoke-Cli @('--json', 'confirm', '--app', $appId) | Out-Null

# A forged link (not signed by the trusted key) must not open the door to another key.
$keys3 = Join-Path $WorkDir 'keys3'
$publicKey3 = (Invoke-Cli @('--json', 'keygen', '--out', $keys3)).Result.public_key
$secretKey3 = Join-Path $keys3 'publisher.key'
Write-Manifest $publicKey3
@'

## [1.4.0] - 2026-11-28
- Forged.
'@ | Add-Content -Encoding utf8 $changelog
$v140 = New-Release '1.4.0' @('--key', $secretKey3, '--previous', (Join-Path $v130 'update.json'), '--rotate-from', $secretKey2)
$doc = Get-Content (Join-Path $v140 'update.json') -Raw | ConvertFrom-Json
$doc.key_rotations[1].signature = $doc.key_rotations[0].signature   # a signature that does not match this link
$doc | ConvertTo-Json -Depth 20 | Set-Content -Encoding utf8 (Join-Path $v140 'update.json')
$null = Invoke-Cli @('--json', 'sign', (Join-Path $v140 'update.json'), '--key', $secretKey3)
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 4) "a forged rotation link is rejected (code $($r.Code))"
Check ((Get-Receipt).version -eq '1.3.0' -and (Get-Receipt).publisher_key -eq $publicKey2) "nothing changed"
Remove-Item (Join-Path $repoDir 'v1.4.0') -Recurse -Force

# --- administrator rights for "all users" (UAC simulated: CYI_TEST_REQUIRE_ELEVATION) ------------
Write-Host "elevation"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--yes')
$env:CYI_TEST_REQUIRE_ELEVATION = '1'
$machineDir   = Join-Path $sandbox 'ProgramFiles\Steady'
$machineState = Join-Path $sandbox "ProgramData\CyInstaller\apps\$appId"
function Get-MachineReceipt { Get-Content (Join-Path $machineState 'receipt.json') -Raw | ConvertFrom-Json }
$r = Invoke-Cli @('--json', 'install', '--repo', 'MrMybal/Steady', '--version', '1.0.0', '--scope', 'machine', '--no-elevate')
Check ($r.Code -eq 9 -and -not (Test-Path $machineState)) "--no-elevate: refused without administrator rights (code $($r.Code))"
$r = Invoke-Cli @('--json', 'install', '--repo', 'MrMybal/Steady', '--version', '1.0.0', '--scope', 'machine')
Check ($r.Code -eq 0 -and $r.Result.status -eq 'ok' -and (Get-MachineReceipt).scope -eq 'machine') "install --scope machine starts an elevated copy (code $($r.Code))"
Check ($r.Output -match 'asking for administrator rights' -and $r.Output -match '"type":"step"') "the events of the elevated copy are shown by the first one"
Check (@(Get-ChildItem $env:TEMP -Directory -Filter 'cyinstall-elevated-*').Count -eq 0) "no event file left"

# The questions of the elevated copy are asked by the console that started it (answers piped here).
$askDir = Join-Path $WorkDir 'asked'
New-Item -ItemType Directory -Force (Join-Path $askDir 'pkg\extras') | Out-Null
Copy-Item $ClientApp (Join-Path $askDir 'pkg\Asked.exe')
Set-Content (Join-Path $askDir 'pkg\extras\extra.txt') 'extra'
$askZip = Join-Path $askDir 'Asked-1.0.0-win-x64.zip'
Compress-Archive -Path (Join-Path $askDir 'pkg\*') -DestinationPath $askZip
$askManifest = Join-Path $askDir 'cyinstaller.json'
@'
{
  "schema_version": 1,
  "app": { "id": "mrmybal.asked", "name": "Asked", "publisher": "CyberAlien" },
  "source": { "github": "MrMybal/Asked" },
  "platforms": { "windows": { "archs": ["x64", "arm64"], "main_executable": "Asked.exe" } },
  "install": { "scopes": ["user", "machine"] },
  "components": [
    { "id": "core", "label": "Asked", "required": true, "files": ["**"] },
    { "id": "extras", "label": "Extras", "files": ["extras/**"] }
  ],
  "options": [
    { "id": "theme", "type": "choice", "label": "Theme", "default": "dark",
      "choices": [ { "value": "dark", "label": "Dark" }, { "value": "light", "label": "Light" } ] }
  ],
  "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
}
'@ | Set-Content -Encoding utf8 $askManifest
$askState = Join-Path $sandbox 'ProgramData\CyInstaller\apps\mrmybal.asked'
$output = "light`ncore`n" | & $Cli install --manifest $askManifest --payload $askZip --version 1.0.0 --scope machine --interactive 2>&1 | ForEach-Object { "$_" }
$code = $LASTEXITCODE
$asked = if (Test-Path (Join-Path $askState 'receipt.json')) { Get-Content (Join-Path $askState 'receipt.json') -Raw | ConvertFrom-Json }
Check ($code -eq 0 -and $asked.options.theme -eq 'light' -and (($asked.components) -join ',') -eq 'core') "the elevated copy got the answers typed in the first console (code $code)"
Check (($output -join "`n") -match 'Theme \{' -and ($output -join "`n") -match 'Components to install') "the questions were shown by the first console"
Check (-not (Test-Path (Join-Path $sandbox 'ProgramFiles\Asked\extras'))) "the component left out is not installed"
$r = Invoke-Cli @('--json', 'uninstall', '--app', 'mrmybal.asked', '--yes')
Check ($r.Code -eq 0 -and -not (Test-Path (Join-Path $askState 'receipt.json'))) "removed (code $($r.Code))"
Check (@(Get-ChildItem $env:TEMP -Directory -Filter 'cyinstall-elevated-*').Count -eq 0) "no question folder left"

# Without rights, checking and downloading only write to the user's profile (never to ProgramData).
$userState   = Join-Path $sandbox "LocalAppData\CyInstaller\machine-apps\$appId"
$machineFile = Join-Path $machineState 'cache'
$r = Invoke-Cli @('--json', 'check', '--app', $appId)
Check ($r.Code -eq 100 -and $r.Output -notmatch 'administrator rights') "check of an all-users installation without rights (code $($r.Code))"
Check ((Test-Path (Join-Path $userState 'cache\update.json')) -and -not (Test-Path $machineFile)) "its cache is in the user's profile"
$r = Invoke-Cli @('--json', 'config', '--app', $appId, 'set', 'auto_download', 'false')
Check ($r.Code -eq 0 -and (Test-Path (Join-Path $userState 'settings.json'))) "update settings without rights, per user (code $($r.Code))"
$before = @(Get-ChildItem $machineState -Recurse -File | ForEach-Object FullName)
$r = Invoke-Cli @('--json', 'update', '--app', $appId, '--download-only')
$after = @(Get-ChildItem $machineState -Recurse -File | ForEach-Object FullName)
$userPayload = Join-Path $userState 'cache\Steady-1.3.0-win-x64.zip'
Check ($r.Code -eq 102 -and $r.Output -notmatch 'administrator rights' -and (Test-Path $userPayload)) "download without rights, into the user's cache (code $($r.Code))"
Check (($before -join '|') -eq ($after -join '|')) "nothing written into ProgramData by the download"
# A user-level program changes the downloaded package: the elevated update must not install it.
$bytes = [IO.File]::ReadAllBytes($userPayload); $bytes[[int]($bytes.Length / 2)] = $bytes[[int]($bytes.Length / 2)] -bxor 0xFF
[IO.File]::WriteAllBytes($userPayload, $bytes)
$r = Invoke-Cli @('--json', 'update', '--app', $appId, '--apply')
Check ($r.Code -eq 0 -and $r.Output -match 'does not match update.json' -and (Get-MachineReceipt).version -eq '1.3.0') "the elevated update re-checks the package from the user's cache and downloads it again (code $($r.Code))"
Check ((Get-Content (Join-Path $machineDir 'readme.txt')) -eq 'v1.3.0') "the genuine 1.3.0 is installed"
$r = Invoke-Cli @('--json', 'startup', '--app', $appId)
Check ($r.Code -eq 0 -and $r.Result.status -eq 'pending') "startup confirmation without rights, per user (code $($r.Code))"
$r = Invoke-Cli @('--json', 'confirm', '--app', $appId)
Check ($r.Code -eq 0 -and $r.Result.status -eq 'confirmed') "confirm without rights"

Remove-Item (Join-Path $machineDir 'readme.txt')
$p = Start-Process -FilePath $engineUi.Replace($installDir, $machineDir) -ArgumentList @('maintenance', '--capture-dir', (Join-Path $shots 'machine-repair'), '--choice', 'repair') -PassThru -Wait
Wait-Gui
Check ((Test-Path (Join-Path $machineDir 'readme.txt')) -and @(Get-ChildItem (Join-Path $shots 'machine-repair') -Filter '*.png').Count -ge 2) "maintenance of an all-users installation: the window restarts elevated and repairs"

$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--yes')
Check ($r.Code -eq 0 -and -not (Test-Path $machineState) -and -not (Test-Path $machineDir)) "uninstall of an all-users installation, elevated (code $($r.Code))"

$p = Start-Process -FilePath (Join-Path $v100 'Steady-1.0.0-win-x64-setup.exe') -ArgumentList @('--scope', 'machine', '--capture-dir', (Join-Path $shots 'machine-setup')) -PassThru -Wait
$deadline = (Get-Date).AddSeconds(90)
while (-not (Test-Path (Join-Path $machineState 'receipt.json')) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 300 }
Wait-Gui
Check ($p.ExitCode -eq 0 -and (Get-MachineReceipt).scope -eq 'machine' -and (Test-Path (Join-Path $machineDir 'ClientApp.exe'))) "the setup for all users continues elevated with the answers given (code $($p.ExitCode))"
Check (@(Get-ChildItem $env:TEMP -Directory -Filter 'cyinstall-answers-*').Count -eq 0) "the answers file is deleted"

# The update window checks without rights, and asks for them only to install.
$p = Start-Process -FilePath $engineUi.Replace($installDir, $machineDir) -ArgumentList @('update', 'ui', '--lang', 'fr', '--capture-dir', (Join-Path $shots 'machine-update')) -PassThru -Wait
Wait-Gui
Check ((Test-Path (Join-Path $userState 'cache\update.json')) -and (Get-MachineReceipt).version -eq '1.3.0') "update window: checked without rights, installed elevated after the click"
Check (@(Get-ChildItem (Join-Path $shots 'machine-update') -Filter '*.png').Count -ge 2) "both windows were drawn"
# The startup window: going back asks for rights on the click.
foreach ($i in 1..3) { $r = Invoke-Cli @('--json', 'startup', '--app', $appId) }
Check ($r.Code -eq 103) "the updated all-users installation never confirmed: rollback suggested (code $($r.Code))"
$p = Start-Process -FilePath $engineUi.Replace($installDir, $machineDir) -ArgumentList @('startup', '--app', $appId, '--capture-dir', (Join-Path $shots 'machine-startup')) -PassThru -Wait
Wait-Gui
Check ((Get-MachineReceipt).version -eq '1.0.0' -and -not (Test-Path (Join-Path $userState 'startup.json'))) "startup window: back to 1.0.0, elevated after the click"
$p = Start-Process -FilePath (Join-Path $v100 'Steady-1.0.0-win-x64-setup.exe') -ArgumentList @('--silent') -PassThru -Wait
Check ($p.ExitCode -eq 18) "a silent setup sees the all-users installation (code $($p.ExitCode))"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--yes', '--clean')
Check ($r.Code -eq 0 -and -not (Test-Path $machineDir)) "removed (code $($r.Code))"
$p = Start-Process -FilePath (Join-Path $v100 'Steady-1.0.0-win-x64-setup.exe') -ArgumentList @('--silent', '--scope', 'machine') -PassThru -Wait
Check ($p.ExitCode -eq 0 -and (Get-MachineReceipt).scope -eq 'machine') "a silent setup for all users elevates itself (code $($p.ExitCode))"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--yes', '--clean')
Remove-Item Env:\CYI_TEST_REQUIRE_ELEVATION
$p = Start-Process -FilePath (Join-Path $v100 'Steady-1.0.0-win-x64-setup.exe') -ArgumentList '--silent' -PassThru -Wait

# --- lost receipt ------------------------------------------------------------------------------
Write-Host "lost receipt"
Remove-Item $stateDir -Recurse -Force
Remove-Item (Join-Path $installDir 'readme.txt')
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 11) "without its receipt the application is unknown (code $($r.Code))"
$r = Invoke-Cli @('--json', 'repair') $engine
Check ($r.Code -eq 0 -and $r.Result.receipt_rebuilt -eq $true) "repair from the installation's engine rebuilds the receipt (code $($r.Code))"
Check ((Get-Content (Join-Path $installDir 'readme.txt')) -eq 'v1.0.0' -and (Get-Receipt).version -eq '1.0.0' -and @((Get-Receipt).files).Count -eq 2) "files restored and listed from the package of 1.0.0"
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "the rebuilt installation verifies OK (code $($r.Code))"

Remove-Item $stateDir -Recurse -Force
Remove-Item "$sbReg\HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\$appId" -Recurse -Force
$r = Invoke-Cli @('--json', 'repair', '--app', $appId)
Check ($r.Code -eq 11) "no receipt and no Apps & features entry: --dir is needed (code $($r.Code))"
$r = Invoke-Cli @('--json', 'repair', '--app', $appId, '--dir', $installDir, '--payload', (Join-Path $v100 'Steady-1.0.0-win-x64.zip'))
Check ($r.Code -eq 0 -and $r.Result.receipt_rebuilt -eq $true -and (Test-Path "$sbReg\HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\$appId")) "repair --dir --payload rebuilds it and registers the application again (code $($r.Code))"
$r = Invoke-Cli @('--json', 'update', '--app', $appId)
Check ($r.Code -eq 0 -and (Get-Receipt).version -eq '1.3.0') "and the rebuilt installation updates normally (code $($r.Code))"

# --- uninstall ---------------------------------------------------------------------------------
Write-Host "uninstall"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--yes')
Check ($r.Code -eq 0 -and -not (Test-Path $stateDir)) "clean uninstall removes the confirmation state too (code $($r.Code))"

Remove-Item Env:\CYI_SANDBOX, Env:\CYI_RELEASES_DIR, Env:\CYI_TEST_NO_ELEVATION
if (Test-Path $sbReg) { Remove-Item $sbReg -Recurse -Force }

if ($script:failures -gt 0) {
    Write-Host "$($script:failures) check(s) failed" -ForegroundColor Red
    exit 1
}
Write-Host "all checks passed" -ForegroundColor Green
exit 0
