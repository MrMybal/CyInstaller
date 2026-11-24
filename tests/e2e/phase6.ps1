# End-to-end test of the phase 6 features (publication): `cyinstall release` builds two complete
# releases the way the GitHub workflow does, then the setup installs the first one and an
# application using client/cyinstall_client.hpp finds, downloads and applies the second one.
# Releases are read from a local folder (CYI_RELEASES_DIR, only honoured in a CYI_SANDBOX).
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

function Invoke-Exe([string] $Exe, [string[]] $Arguments) {
    $output = & $Exe @Arguments 2>&1 | ForEach-Object { "$_" }
    [pscustomobject]@{ Code = $LASTEXITCODE; Output = ($output -join "`n") }
}

function Same($a, $b) { @($a).Count -eq @($b).Count -and -not (Compare-Object @($a) @($b) -CaseSensitive) }

function Wait-Until([scriptblock] $Condition, [int] $Seconds = 60) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 250
    }
    return $false
}

# --- Setup: a repository laid out like an application's (docs/02-repository-convention.md) -----
if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
$sandbox  = Join-Path $WorkDir 'sandbox'
$releases = Join-Path $WorkDir 'releases'
$repoDir  = Join-Path $releases 'MrMybal\Client'
$repo     = Join-Path $WorkDir 'repo'
$cyDir    = Join-Path $repo '.cyinstaller'
New-Item -ItemType Directory -Force $sandbox, $repoDir, (Join-Path $cyDir 'hooks') | Out-Null
$env:CYI_SANDBOX      = $sandbox
$env:CYI_RELEASES_DIR = $releases
$env:CYI_TEST_NO_ELEVATION = '1'
$sbReg = 'HKCU:\Software\CyInstaller-Sandbox'
if (Test-Path $sbReg) { Remove-Item $sbReg -Recurse -Force }

$appId      = 'mrmybal.client'
$installDir = Join-Path $sandbox 'LocalAppData\Programs\Client App'
$hookMarker = Join-Path $sandbox 'hook-marker.txt'
$env:CYI_CLIENT_MARKER = Join-Path $sandbox 'client-marker.txt'

$keys = Join-Path $WorkDir 'keys'
$r = Invoke-Cli @('--json', 'keygen', '--out', $keys)
$publicKey = $r.Result.public_key
$secretKey = Join-Path $keys 'publisher.key'

$manifest = Join-Path $cyDir 'cyinstaller.json'
@"
{
  "schema_version": 1,
  "app": { "id": "$appId", "name": "Client App", "publisher": "CyberAlien", "file_name": "ClientApp" },
  "source": { "github": "MrMybal/Client" },
  "platforms": { "windows": { "archs": ["x64"], "main_executable": "ClientApp.exe" } },
  "integration": { "shortcuts": [ { "location": "start_menu", "name": "{app.name}", "target": "{install_dir}/ClientApp.exe" } ] },
  "hooks": { "post_install": { "run": "{install_dir}/_hooks/post-install.cmd", "args": ["{home}/../hook-marker.txt"] } },
  "signing": { "publisher_key": "$publicKey" }
}
"@ | Set-Content -Encoding utf8 $manifest
@'
@echo off
echo %CYI_OPERATION%;%CYI_VERSION%>> "%~1"
exit /b 0
'@ | Set-Content -Encoding ascii (Join-Path $cyDir 'hooks\post-install.cmd')

$changelog = Join-Path $repo 'CHANGELOG.md'
@'
# Changelog

## [1.1.0] - 2026-11-24
<!-- cyinstaller: severity=recommended -->
### Added
- Automatic updates through cyinstall_client.hpp.

## [1.0.0] - 2026-11-01
- First release.
'@ | Set-Content -Encoding utf8 $changelog

# "Authenticode" stand-in: records every file it is asked to sign.
$signLog = Join-Path $WorkDir 'signed.log'
$fakeSign = Join-Path $WorkDir 'fake-sign.cmd'
@"
@echo off
echo %~nx1>> "$signLog"
exit /b 0
"@ | Set-Content -Encoding ascii $fakeSign
$signCommand = "`"$fakeSign`" {file}"

function New-Build([string] $Version) {
    $dir = Join-Path $WorkDir "build-$Version"
    New-Item -ItemType Directory -Force $dir | Out-Null
    Copy-Item $ClientApp (Join-Path $dir 'ClientApp.exe')
    Set-Content (Join-Path $dir 'readme.txt') "v$Version"
    return $dir
}
$build100 = New-Build '1.0.0'
$build110 = New-Build '1.1.0'
function Release-Args([string] $Version, [string] $AppDir, [string] $Out) {
    @('--json', 'release', '--manifest', $manifest, '--changelog', $changelog, '--app-dir', $AppDir,
      '--version', $Version, '--out', $Out, '--key', $secretKey)
}

# --- cyinstall release -------------------------------------------------------------------------
Write-Host "release"
$v100 = Join-Path $repoDir 'v1.0.0'
$notes = Join-Path $WorkDir 'notes-1.0.0.md'
$r = Invoke-Cli ((Release-Args '1.0.0' $build100 $v100) + @('--sign-command', $signCommand, '--notes-file', $notes))
Check ($r.Code -eq 0 -and $r.Result.tag -eq 'v1.0.0' -and $r.Result.signed_executables -eq $true) "release 1.0.0 built (code $($r.Code))"
if ($r.Code -ne 0) { $r.Output | Write-Host }
$expected = @('ClientApp-1.0.0-win-x64-setup.exe', 'ClientApp-1.0.0-win-x64.zip', 'ClientApp-win-x64-websetup.exe',
              'SHA256SUMS.txt', 'cyinstall-win-x64.zip', 'cyinstaller.json', 'update.json', 'update.json.sig')
$files = @(Get-ChildItem $v100 -File | ForEach-Object Name)
Check (Same $files $expected) "the release contains every asset ($($files -join ', '))"
Check (-not (Test-Path "$v100.work")) "no work folder left"
$signed = @(Get-Content $signLog)
Check (Same $signed @('ClientApp-1.0.0-win-x64-setup.exe', 'ClientApp-win-x64-websetup.exe', 'cyinstall-ui.exe', 'cyinstall.exe')) "the signing command ran on the 4 executables"

$sums = Get-Content (Join-Path $v100 'SHA256SUMS.txt')
$bad = $sums | Where-Object { $p = $_ -split '  '; (Get-FileHash (Join-Path $v100 $p[1]) -Algorithm SHA256).Hash.ToLower() -ne $p[0] }
Check ($sums.Count -eq 7 -and -not $bad) "SHA256SUMS.txt matches the files"
$u = Get-Content (Join-Path $v100 'update.json') -Raw | ConvertFrom-Json
Check ($u.version -eq '1.0.0' -and $u.assets.'win-x64'.payload.file -eq 'ClientApp-1.0.0-win-x64.zip') "update.json describes the release"
Check ((Get-Content $notes -Raw) -match 'First release') "release notes written for the GitHub release"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $v100 'ClientApp-1.0.0-win-x64.zip'))
$entries = @($zip.Entries | ForEach-Object FullName); $zip.Dispose()
Check (Same $entries @('ClientApp.exe', '_hooks/post-install.cmd', 'readme.txt')) "the package holds the application and the hooks in _hooks/"
$zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $v100 'cyinstall-win-x64.zip'))
$entries = @($zip.Entries | ForEach-Object FullName); $zip.Dispose()
Check (Same $entries @('cyinstall-ui.exe', 'cyinstall.exe')) "the engine archive holds both executables"

Write-Host "release checks"
$prev = Join-Path $v100 'update.json'
$r = Invoke-Cli ((Release-Args '1.0.0' $build100 (Join-Path $WorkDir 'again')) + @('--previous', $prev))
Check ($r.Code -eq 2 -and -not (Test-Path (Join-Path $WorkDir 'again'))) "a version not greater than the published one is refused (code $($r.Code))"
$r = Invoke-Cli (Release-Args '1.2.0' $build110 (Join-Path $WorkDir 'nolog'))
Check ($r.Code -eq 3) "a version missing from the CHANGELOG is refused (code $($r.Code))"
$otherKeys = Join-Path $WorkDir 'other-keys'
$null = Invoke-Cli @('--json', 'keygen', '--out', $otherKeys)
$r = Invoke-Cli ((Release-Args '1.1.0' $build110 (Join-Path $WorkDir 'wrongkey')) -replace [regex]::Escape($secretKey), (Join-Path $otherKeys 'publisher.key'))
Check ($r.Code -eq 4) "a key that does not match publisher_key is refused (code $($r.Code))"
$r = Invoke-Cli (Release-Args '1.1.0' $build110 $v100)
Check ($r.Code -eq 2) "a non-empty output folder is refused (code $($r.Code))"
New-Item -ItemType Directory (Join-Path $build110 '_cyinstall') | Out-Null
$r = Invoke-Cli (Release-Args '1.1.0' $build110 (Join-Path $WorkDir 'reserved'))
Check ($r.Code -eq 2) "an application folder with _cyinstall/ is refused (code $($r.Code))"
Remove-Item (Join-Path $build110 '_cyinstall')
$doc = Get-Content $manifest -Raw | ConvertFrom-Json
$doc.app.id = 'mrmybal.renamed'
$renamed = Join-Path $WorkDir 'renamed.json'
$doc | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 $renamed
$r = Invoke-Cli (((Release-Args '1.1.0' $build110 (Join-Path $WorkDir 'renamed')) -replace [regex]::Escape($manifest), $renamed) + @('--previous', $prev))
Check ($r.Code -eq 3) "a changed app.id is refused (code $($r.Code))"

$v110 = Join-Path $repoDir 'v1.1.0'
$env:CYINSTALLER_SIGNING_KEY = (Get-Content $secretKey -Raw)
$args110 = (Release-Args '1.1.0' $build110 $v110) | Where-Object { $_ -ne '--key' -and $_ -ne $secretKey }
$r = Invoke-Cli ($args110 + @('--previous', $prev, '--no-websetup'))
Remove-Item Env:\CYINSTALLER_SIGNING_KEY
Check ($r.Code -eq 0 -and $r.Result.signed_executables -eq $false) "release 1.1.0 built with the key from CYINSTALLER_SIGNING_KEY (code $($r.Code))"
Check (-not (Test-Path (Join-Path $v110 'ClientApp-win-x64-websetup.exe'))) "--no-websetup skips the online setup"
$u = Get-Content (Join-Path $v110 'update.json') -Raw | ConvertFrom-Json
Check ($u.severity -eq 'recommended' -and (($u.changelog | ForEach-Object version) -join ',') -eq '1.1.0,1.0.0') "update.json 1.1.0 carries the history"
$r = Invoke-Cli @('--json', 'release-manifest', '--manifest', $manifest, '--changelog', $changelog, '--version', '1.1.0',
                  '--assets', $v110, '--out', (Join-Path $WorkDir 'check-update.json'))
Check ($r.Code -eq 0) "release-manifest still works on its own"

# --- the client header -------------------------------------------------------------------------
Write-Host "client outside an installation"
$x = Invoke-Exe $ClientApp @('--check')
Check ($x.Code -eq 2 -and $x.Output -match 'not installed') "the client knows it was not installed by CyInstaller (code $($x.Code))"

Write-Host "setup 1.0.0"
$setup = Join-Path $v100 'ClientApp-1.0.0-win-x64-setup.exe'
$p = Start-Process -FilePath $setup -ArgumentList '--silent' -PassThru -Wait
Check ($p.ExitCode -eq 0 -and (Test-Path (Join-Path $installDir 'ClientApp.exe'))) "the released setup installs silently (code $($p.ExitCode))"
Check ((Get-Content $hookMarker -ErrorAction SilentlyContinue) -contains 'install;1.0.0') "the hook shipped in _hooks/ ran"
$client = Join-Path $installDir 'ClientApp.exe'

Write-Host "client in the installation"
$x = Invoke-Exe $client @('--check')
Check ($x.Code -eq 100 -and $x.Output -match 'status=update_available latest=1.1.0 severity=recommended') "check from the application: 1.1.0 available ($($x.Output))"
$r = Invoke-Cli @('--json', 'info')
Check ($r.Code -eq 0) "info without --app from outside an installation still works (code $($r.Code))"
$r = Invoke-Cli @('--json', 'check')
Check ($r.Code -eq 2) "check without --app outside an installation is refused (code $($r.Code))"

$x = Invoke-Exe $client @('--update')
Check ($x.Code -eq 0) "the application downloads the update and starts the updater (code $($x.Code) $($x.Output))"
$updated = Wait-Until { (Test-Path $env:CYI_CLIENT_MARKER) -and ((Get-Content $env:CYI_CLIENT_MARKER) -contains 'updated-from=1.0.0') }
Check $updated "the application was updated and restarted with --cy-updated-from 1.0.0"
Check ((Get-Content (Join-Path $installDir 'readme.txt')) -eq 'v1.1.0') "files of 1.1.0 installed"
Get-CimInstance Win32_Process -Filter "Name='ClientApp.exe'" | Where-Object { $_.CommandLine -like '*--cy-updated-from*' } |
    ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
Start-Sleep -Milliseconds 500
$x = Invoke-Exe $client @('--check')
Check ($x.Code -eq 0 -and $x.Output -match 'status=up_to_date') "check from the application: up to date ($($x.Output))"
$x = Invoke-Exe (Join-Path $installDir '_cyinstall\cyinstall.exe') @('--json', 'verify')
Check ($x.Code -eq 0) "the installation's engine verifies its own application without --app (code $($x.Code))"

Write-Host "uninstall"
$x = Invoke-Exe (Join-Path $installDir '_cyinstall\cyinstall.exe') @('--json', 'uninstall', '--clean', '--yes')
$gone = Wait-Until { -not (Test-Path $installDir) } 30
Check ($x.Code -eq 0 -and $gone) "uninstall without --app from the installation's engine (code $($x.Code))"

Remove-Item Env:\CYI_SANDBOX, Env:\CYI_RELEASES_DIR, Env:\CYI_TEST_NO_ELEVATION, Env:\CYI_CLIENT_MARKER
if (Test-Path $sbReg) { Remove-Item $sbReg -Recurse -Force }

if ($script:failures -gt 0) {
    Write-Host "$($script:failures) check(s) failed" -ForegroundColor Red
    exit 1
}
Write-Host "all checks passed" -ForegroundColor Green
exit 0
