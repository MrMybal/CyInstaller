# End-to-end test of the phase 2 features (components, hooks, legacy cleanup, integrations,
# verify / repair / modify, interactive options), run in a sandbox (CYI_SANDBOX).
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

function Invoke-Cli([string[]] $Arguments, [string] $InputText = $null) {
    if ($null -ne $InputText) { $output = $InputText | & $Cli @Arguments 2>&1 | ForEach-Object { "$_" } }
    else { $output = & $Cli @Arguments 2>&1 | ForEach-Object { "$_" } }
    $code = $LASTEXITCODE
    $result = $null
    foreach ($line in $output) {
        if ($line.StartsWith('{')) {
            try { $obj = $line | ConvertFrom-Json; if ($obj.type -eq 'result') { $result = $obj } } catch {}
        }
    }
    if ($code -ne 0 -and $env:CYI_E2E_VERBOSE) { $output | Write-Host }
    [pscustomobject]@{ Code = $code; Output = $output; Result = $result }
}

function Reg([string] $Hive, [string] $Key) { "HKCU:\Software\CyInstaller-Sandbox\$Hive\$Key" }

# --- Setup -------------------------------------------------------------------------------------
if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
$sandbox = Join-Path $WorkDir 'sandbox'
New-Item -ItemType Directory -Force $sandbox | Out-Null
$env:CYI_SANDBOX = $sandbox
Remove-Item Env:\CYI_TEST_FAIL -ErrorAction SilentlyContinue
if (Test-Path 'HKCU:\Software\CyInstaller-Sandbox') { Remove-Item 'HKCU:\Software\CyInstaller-Sandbox' -Recurse -Force }

$appId      = 'mrmybal.full'
$installDir = Join-Path $sandbox 'LocalAppData\Programs\Full App'
$configDir  = Join-Path $sandbox 'AppData\CyberAlien\Full App'
$marker     = Join-Path $sandbox 'hook-marker.txt'
$startLink  = Join-Path $sandbox 'StartMenu\Full App.lnk'
$deskLink   = Join-Path $sandbox 'Desktop\Full App.lnk'
$uninstKey  = Reg 'HKCU' "Software\Microsoft\Windows\CurrentVersion\Uninstall\$appId"
$progKey    = Reg 'HKCU' 'Software\Classes\MrMybal.Full.Doc'
$extKey     = Reg 'HKCU' 'Software\Classes\.cyfull'
$urlKey     = Reg 'HKCU' 'Software\Classes\cyfull'
$envKey     = Reg 'HKCU' 'Environment'
$customKey  = Reg 'HKCU' 'Software\CyberAlien\Full App'

# A previous installation made by "another installer".
$oldUninstKey = Reg 'HKCU' 'Software\Microsoft\Windows\CurrentVersion\Uninstall\FullAppOld'
$oldDir       = Join-Path $sandbox 'LocalAppData\Programs\Full App Old'
$oldConfig    = Join-Path $sandbox 'AppData\Full App Old'
$oldMarker    = Join-Path $sandbox 'old-uninstaller-ran.txt'
New-Item -ItemType Directory -Force $oldDir, $oldConfig | Out-Null
Set-Content (Join-Path $oldDir 'old.exe') 'old'
Set-Content (Join-Path $oldConfig 'settings.ini') 'migrated=yes'
New-Item -Force $oldUninstKey | Out-Null
Set-ItemProperty $oldUninstKey -Name QuietUninstallString -Value "C:\Windows\System32\cmd.exe /c echo ran> `"$oldMarker`""

# Package: core files, an optional "examples" component (default on), "plugins" (default off), a hook.
$pkg = Join-Path $WorkDir 'pkg'
New-Item -ItemType Directory -Force (Join-Path $pkg 'examples'), (Join-Path $pkg 'plugins'), (Join-Path $pkg 'hooks'), (Join-Path $pkg 'bin') | Out-Null
Copy-Item $SampleApp (Join-Path $pkg 'FullApp.exe')
Set-Content (Join-Path $pkg 'readme.txt') 'hello'
Set-Content (Join-Path $pkg 'bin\tool.cmd') '@echo tool'
Set-Content (Join-Path $pkg 'examples\demo.txt') 'demo'
Set-Content (Join-Path $pkg 'plugins\extra.dll') 'plugin'
@'
@echo off
if defined CYI_TEST_FAIL exit /b 1
set ok=no
if exist "%CYI_OPTIONS_FILE%" set ok=yes
echo %CYI_OPERATION%;%CYI_VERSION%;%CYI_UI%;options-file=%ok%>> "%~1"
exit /b 0
'@ | Set-Content -Encoding ascii (Join-Path $pkg 'hooks\hook.cmd')
$payload = Join-Path $WorkDir 'FullApp-2.0.0-win-x64.zip'
Compress-Archive -Path (Join-Path $pkg '*') -DestinationPath $payload
$sha = (Get-FileHash $payload -Algorithm SHA256).Hash.ToLower()

$manifest = Join-Path $WorkDir 'cyinstaller.json'
@'
{
  "schema_version": 1,
  "app": { "id": "mrmybal.full", "name": "Full App", "publisher": "CyberAlien" },
  "source": { "github": "MrMybal/Full" },
  "platforms": { "windows": { "archs": ["x64", "arm64"], "main_executable": "FullApp.exe" } },
  "files": { "mutable": ["user-settings.json"] },
  "components": [
    { "id": "core", "label": "Full App", "required": true, "files": ["**"] },
    { "id": "examples", "label": { "en": "Examples", "fr": "Exemples" }, "files": ["examples/**"] },
    { "id": "plugins", "label": "Plugins", "default": false, "files": ["plugins/**"] }
  ],
  "options": [
    { "id": "port", "type": "int", "default": 8080, "min": 1024, "max": 65535 },
    { "id": "theme", "type": "choice", "default": "dark", "choices": ["dark", "light"], "page": "advanced" }
  ],
  "option_pages": [
    { "id": "general", "title": "Settings" },
    { "id": "advanced", "title": "Advanced", "collapsed": true }
  ],
  "integration": {
    "shortcuts": [
      { "location": "start_menu", "name": "{app.name}", "target": "{install_dir}/FullApp.exe" },
      { "location": "desktop", "name": "{app.name}", "target": "{install_dir}/FullApp.exe", "option": "desktop_shortcut" }
    ],
    "file_associations": [
      { "extension": ".cyfull", "prog_id": "MrMybal.Full.Doc", "description": "Full App document",
        "command": "\"{install_dir}/FullApp.exe\" \"%1\"" }
    ],
    "url_protocols": [ { "scheme": "cyfull", "command": "\"{install_dir}/FullApp.exe\" --url \"%1\"" } ],
    "path_env": { "dirs": ["{install_dir}/bin"] },
    "registry": [ { "key": "Software/{app.publisher}/{app.name}", "values": { "InstallDir": "{install_dir}", "Answer": 42 } } ]
  },
  "hooks": {
    "post_install":  { "run": "{install_dir}/hooks/hook.cmd", "args": ["{home}/../hook-marker.txt"], "timeout_s": 30 },
    "post_repair":   { "run": "{install_dir}/hooks/hook.cmd", "args": ["{home}/../hook-marker.txt"] },
    "post_modify":   { "run": "{install_dir}/hooks/hook.cmd", "args": ["{home}/../hook-marker.txt"] },
    "pre_uninstall": { "run": "{install_dir}/hooks/hook.cmd", "args": ["{home}/../hook-marker.txt"], "on_failure": "warn" }
  },
  "legacy": {
    "detect": [ { "type": "registry_key", "key": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/FullAppOld" } ],
    "actions": [
      { "type": "run_uninstaller", "from_registry": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/FullAppOld" },
      { "type": "migrate", "from": "{appdata}/Full App Old", "to": "{paths.config}" },
      { "type": "delete_path", "path": "{programs}/Full App Old" },
      { "type": "delete_registry", "key": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/FullAppOld" }
    ]
  },
  "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
}
'@ | Set-Content -Encoding utf8 $manifest

function Get-Receipt { Get-Content (Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId\receipt.json") -Raw | ConvertFrom-Json }

# --- options tools -----------------------------------------------------------------------------
Write-Host "options"
$answers = Join-Path $WorkDir 'answers.json'
$r = Invoke-Cli @('--json', 'options', '--manifest', $manifest, '--export-defaults', '--out', $answers)
Check ($r.Code -eq 0 -and (Test-Path $answers)) "export-defaults writes an answer file"
$doc = Get-Content $answers -Raw | ConvertFrom-Json
Check ($doc.options.port -eq 8080 -and $doc.options.add_to_path -eq $false) "answer file has the defaults (built-in options included)"
Check (($doc.components -join ',') -eq 'core,examples') "answer file has the default components"
$r = Invoke-Cli @('--json', 'options', '--manifest', $manifest, '--schema')
Check ($r.Code -eq 0 -and ($r.Result.document.options | Where-Object id -eq 'theme').page -eq 'advanced') "schema describes the options"

# --- install with legacy cleanup, hooks, integrations -------------------------------------------
Write-Host "install"
$doc.options.port = 9000
$doc.options.add_to_path = $true
$doc | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 $answers
$r = Invoke-Cli @('--json', 'install', '--manifest', $manifest, '--payload', $payload, '--version', '2.0.0', '--sha256', $sha, '--options', $answers)
Check ($r.Code -eq 0) "install succeeds (code $($r.Code))"
Check (Test-Path $oldMarker) "legacy: previous uninstaller was run"
Check (-not (Test-Path $oldDir)) "legacy: old program folder deleted"
Check (-not (Test-Path $oldUninstKey)) "legacy: old uninstall entry deleted"
Check ((Get-Content (Join-Path $configDir 'settings.ini') -ErrorAction SilentlyContinue) -eq 'migrated=yes') "legacy: old configuration migrated"
Check (Test-Path (Join-Path $installDir 'examples\demo.txt')) "default component installed"
Check (-not (Test-Path (Join-Path $installDir 'plugins\extra.dll'))) "optional component not installed"
Check ((Get-Content $marker -ErrorAction SilentlyContinue) -contains 'install;2.0.0;silent;options-file=yes') "post_install hook ran with its environment"
Check ((Get-ItemProperty (Join-Path $progKey 'shell\open\command')).'(default)' -like '*FullApp.exe" "%1"') "file association command registered"
Check ((Get-ItemProperty $extKey).'(default)' -eq 'MrMybal.Full.Doc') "extension points to the ProgID"
Check ((Get-ItemProperty (Join-Path $extKey 'OpenWithProgids')).PSObject.Properties.Name -contains 'MrMybal.Full.Doc') "ProgID listed in OpenWithProgids"
Check ((Get-ItemProperty $urlKey).PSObject.Properties.Name -contains 'URL Protocol') "URL protocol registered"
Check ((Get-ItemProperty $envKey).Path -like "*Full App\bin*") "bin folder added to PATH"
Check ((Get-ItemProperty $customKey).Answer -eq 42 -and (Get-ItemProperty $customKey).InstallDir -like '*Full App') "custom registry values written"
Check ((Get-ItemProperty $uninstKey).ModifyPath -like '*cyinstall-ui.exe*maintenance --app mrmybal.full*') "Modify in Apps & features opens the maintenance window"
$appInstall = Get-Content (Join-Path $installDir '_cyinstall\app-install.json') -Raw | ConvertFrom-Json
Check ($appInstall.options.port -eq 9000 -and ($appInstall.components -join ',') -eq 'core,examples') "app-install.json has options and components"

# --- verify / repair ---------------------------------------------------------------------------
Write-Host "verify and repair"
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "fresh installation verifies OK (code $($r.Code))"
Set-Content (Join-Path $installDir 'user-settings.json') '{}'       # mutable file: not a problem
Set-Content (Join-Path $installDir 'notes.txt') 'mine'               # extra file: information only
Remove-Item (Join-Path $installDir 'readme.txt')
Set-Content (Join-Path $installDir 'examples\demo.txt') 'tampered'
Remove-Item $startLink
Remove-ItemProperty $envKey -Name Path
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 13) "damaged installation reported with VERIFY_FAILED (code $($r.Code))"
Check (($r.Result.missing -contains 'readme.txt') -and ($r.Result.modified -contains 'examples/demo.txt')) "missing and modified files listed"
Check ($r.Result.integrations_missing.Count -eq 2) "missing shortcut and PATH entry listed"
Check ($r.Result.extra -contains 'notes.txt' -and -not ($r.Result.extra -contains 'user-settings.json')) "extra files listed, mutable ones ignored"

$r = Invoke-Cli @('--json', 'repair', '--app', $appId, '--payload', $payload)
Check ($r.Code -eq 0) "repair succeeds (code $($r.Code))"
Check ((Get-Content (Join-Path $installDir 'readme.txt')) -eq 'hello') "missing file restored"
Check ((Get-Content (Join-Path $installDir 'examples\demo.txt')) -eq 'demo') "modified file restored"
Check (Test-Path $startLink) "shortcut restored"
Check ((Get-ItemProperty $envKey -ErrorAction SilentlyContinue).Path -like "*Full App\bin*") "PATH entry restored"
Check (Test-Path (Join-Path $installDir 'notes.txt')) "extra file kept"
Check ((Get-Content $marker) -contains 'repair;2.0.0;silent;options-file=yes') "post_repair hook ran"
Check (-not (Test-Path "$installDir.cy-backup") -and -not (Test-Path "$installDir.cy-staging")) "no backup or staging folder left"
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "verify OK after repair (code $($r.Code))"

$wrong = Join-Path $WorkDir 'wrong.zip'
Set-Content (Join-Path $pkg 'readme.txt') 'other version'
Compress-Archive -Path (Join-Path $pkg '*') -DestinationPath $wrong
Set-Content (Join-Path $pkg 'readme.txt') 'hello'
Remove-Item (Join-Path $installDir 'readme.txt')
$r = Invoke-Cli @('--json', 'repair', '--app', $appId, '--payload', $wrong)
Check ($r.Code -eq 4) "repair refuses a package of another version (code $($r.Code))"
Check (-not (Test-Path (Join-Path $installDir 'readme.txt'))) "nothing restored from the wrong package"
$r = Invoke-Cli @('--json', 'repair', '--app', $appId, '--payload', $payload)
Check ($r.Code -eq 0) "repair with the right package (code $($r.Code))"

# --- modify ------------------------------------------------------------------------------------
Write-Host "modify"
$r = Invoke-Cli @('--json', 'modify', '--app', $appId, '--set', 'desktop_shortcut=false', '--set', 'theme=light')
Check ($r.Code -eq 0) "modify options succeeds (code $($r.Code))"
Check (-not (Test-Path $deskLink)) "desktop shortcut removed"
Check ((Get-Receipt).options.theme -eq 'light') "new option value saved"
Check ((Get-Content $marker) -contains 'modify;2.0.0;silent;options-file=yes') "post_modify hook ran"

# The components of an answer file (written by --show) are used when --components is not given.
$current = Join-Path $WorkDir 'current.json'
$r = Invoke-Cli @('--json', 'options', '--app', $appId, '--show', '--out', $current)
$doc = Get-Content $current -Raw | ConvertFrom-Json
$doc.components = @('core', 'plugins')
$doc | Add-Member -NotePropertyName 'componets' -NotePropertyValue @('core')
$doc | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 $current
$r = Invoke-Cli @('--json', 'modify', '--app', $appId, '--options', $current, '--payload', $payload)
Check ($r.Code -eq 2) "an answer file with an unknown key is refused (code $($r.Code))"
$doc.PSObject.Properties.Remove('componets')
$doc | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 $current
$r = Invoke-Cli @('--json', 'modify', '--app', $appId, '--options', $current, '--payload', $payload)
Check ($r.Code -eq 0) "modify components from an answer file succeeds (code $($r.Code))"
Check (Test-Path (Join-Path $installDir 'plugins\extra.dll')) "component added"
Check (-not (Test-Path (Join-Path $installDir 'examples'))) "component removed"
Check ((((Get-Receipt).components) -join ',') -eq 'core,plugins') "receipt has the new components"

$env:CYI_TEST_FAIL = '1'
$r = Invoke-Cli @('--json', 'modify', '--app', $appId, '--set', 'desktop_shortcut=true', '--set', 'add_to_path=false')
Remove-Item Env:\CYI_TEST_FAIL
Check ($r.Code -eq 15) "failing post_modify hook reported with HOOK_FAILED (code $($r.Code))"
Check (-not (Test-Path $deskLink)) "rollback: desktop shortcut not created"
Check ((Get-ItemProperty $envKey).Path -like "*Full App\bin*") "rollback: PATH entry still there"
Check ((Get-Receipt).options.desktop_shortcut -eq $false) "rollback: receipt unchanged"
Check (-not (Test-Path (Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId\transaction.json"))) "no transaction journal left"
$r = Invoke-Cli @('--json', 'verify', '--app', $appId)
Check ($r.Code -eq 0) "installation still consistent (code $($r.Code))"

$r = Invoke-Cli @('--json', 'modify', '--app', $appId, '--set', 'port=80')
Check ($r.Code -eq 2) "invalid option value refused (code $($r.Code))"

# --- clean uninstall ---------------------------------------------------------------------------
Write-Host "clean uninstall"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--yes')
Check ($r.Code -eq 0) "clean uninstall succeeds (code $($r.Code))"
Check ((Get-Content $marker) -contains 'uninstall;2.0.0;silent;options-file=yes') "pre_uninstall hook ran"
Start-Sleep -Seconds 4
Check (-not (Test-Path $installDir)) "install folder removed"
Check (-not (Test-Path $progKey) -and -not (Test-Path $extKey) -and -not (Test-Path $urlKey)) "association and protocol keys removed"
Check (-not ((Get-ItemProperty $envKey -ErrorAction SilentlyContinue).Path -like '*Full App*')) "PATH entry removed"
Check (-not (Test-Path $customKey)) "custom registry key removed"
Check (-not (Test-Path $uninstKey)) "uninstall entry removed"
Check (-not (Test-Path $configDir)) "migrated configuration removed (clean)"

# --- interactive install (answers piped to --interactive) --------------------------------------
Write-Host "interactive install"
# Questions: port, desktop_shortcut, add_to_path, associate_files (advanced page skipped), then components.
$r = Invoke-Cli @('install', '--interactive', '--manifest', $manifest, '--payload', $payload, '--version', '2.0.0', '--sha256', $sha) "7000`nn`n`n`ncore`n"
Check ($r.Code -eq 0) "interactive install succeeds (code $($r.Code))"
$receipt = Get-Receipt
Check ($receipt.options.port -eq 7000 -and $receipt.options.desktop_shortcut -eq $false) "answers applied"
Check ($receipt.options.theme -eq 'dark') "collapsed page kept its default"
Check (($receipt.components -join ',') -eq 'core' -and -not (Test-Path (Join-Path $installDir 'examples'))) "component choice applied"
$r = Invoke-Cli @('--json', 'uninstall', '--app', $appId, '--clean', '--yes')
Check ($r.Code -eq 0) "uninstall (code $($r.Code))"

# --- Cleanup -----------------------------------------------------------------------------------
Start-Sleep -Seconds 3
if (Test-Path 'HKCU:\Software\CyInstaller-Sandbox') { Remove-Item 'HKCU:\Software\CyInstaller-Sandbox' -Recurse -Force }
Remove-Item Env:\CYI_SANDBOX

if ($script:failures -gt 0) {
    Write-Host "$($script:failures) check(s) failed" -ForegroundColor Red
    exit 1
}
Write-Host "all checks passed" -ForegroundColor Green
exit 0
