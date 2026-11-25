# Interface test: builds a real setup with `cyinstall pack`, then lets cyinstall-ui.exe go through
# every page on its own (--capture-dir), taking a PNG of each one, in a sandbox (CYI_SANDBOX).
# Scenarios: install, modify, repair, update window, update from a newer setup, silent setup, uninstall.
param(
    [Parameter(Mandatory)] [string] $Cli,
    [Parameter(Mandatory)] [string] $SampleApp,
    [Parameter(Mandatory)] [string] $WorkDir,
    [string] $Lang = 'fr'
)

$ErrorActionPreference = 'Stop'
$script:failures = 0
function Check([bool] $condition, [string] $message) {
    if ($condition) { Write-Host "  ok   $message" }
    else { Write-Host "  FAIL $message" -ForegroundColor Red; $script:failures++ }
}
function Run-Gui([string] $Exe, [string[]] $Arguments) {
    $p = Start-Process -FilePath $Exe -ArgumentList $Arguments -PassThru -Wait
    return $p.ExitCode
}

if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
$sandbox = Join-Path $WorkDir 'sandbox'
$shots   = Join-Path $WorkDir 'shots'
New-Item -ItemType Directory -Force $sandbox, $shots | Out-Null
$env:CYI_SANDBOX = $sandbox
$env:CYI_TEST_NO_ELEVATION = '1'
$env:CYI_RELEASES_DIR = Join-Path $WorkDir 'releases'
if (Test-Path 'HKCU:\Software\CyInstaller-Sandbox') { Remove-Item 'HKCU:\Software\CyInstaller-Sandbox' -Recurse -Force }
$appId = 'mrmybal.demo'
$installDir = Join-Path $sandbox 'LocalAppData\Programs\Demo App'

# --- A demo application ------------------------------------------------------------------------
$repo = Join-Path $WorkDir 'DemoApp'
$cyi  = Join-Path $repo '.cyinstaller'
New-Item -ItemType Directory -Force $cyi | Out-Null
Copy-Item (Join-Path $PSScriptRoot '..\..\assets\cyinstaller.ico') (Join-Path $cyi 'icon.ico')
@'
MIT License

Copyright (c) 2026 CyberAlien

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.
'@ | Set-Content -Encoding utf8 (Join-Path $cyi 'LICENSE.txt')

$keys = Join-Path $WorkDir 'keys'
$k = (& $Cli --json keygen --out $keys | Select-Object -Last 1 | ConvertFrom-Json).public_key

$tool = Join-Path $WorkDir 'tool-setup.cmd'
"@reg add `"HKCU\Software\CyInstaller-Sandbox\HKCU\Software\DemoTool`" /v Version /d 3.2.1 /f >nul`r`n@exit /b 0" | Set-Content -Encoding ascii $tool
$toolSha = (Get-FileHash $tool -Algorithm SHA256).Hash.ToLower()
$toolUrl = 'file:///' + ($tool -replace '\\', '/')

$manifest = Join-Path $cyi 'cyinstaller.json'
@"
{
  "schema_version": 1,
  "app": { "id": "$appId", "name": "Demo App", "publisher": "CyberAlien",
           "description": { "en": "A demonstration application for CyInstaller.", "fr": "Une application de démonstration pour CyInstaller." },
           "icon": "icon.ico", "license": "LICENSE.txt" },
  "source": { "github": "MrMybal/DemoApp" },
  "platforms": { "windows": { "archs": ["x64", "arm64"], "main_executable": "DemoApp.exe" } },
  "install": { "launch_after_install": true },
  "paths": { "extra": [ { "path": "{options.projects_dir}", "category": "user_files" } ] },
  "components": [
    { "id": "core", "label": { "en": "Demo App", "fr": "Demo App" }, "required": true, "files": ["**"] },
    { "id": "examples", "label": { "en": "Examples", "fr": "Exemples" }, "description": { "en": "Sample projects.", "fr": "Projets d'exemple." }, "files": ["examples/**"] },
    { "id": "plugins", "label": "Plugins", "default": false, "files": ["plugins/**"] }
  ],
  "options": [
    { "id": "projects_dir", "type": "path", "label": { "en": "Projects folder", "fr": "Dossier des projets" }, "default": "{documents}/Demo App", "create": true },
    { "id": "start_with_windows", "type": "bool", "label": { "en": "Start with Windows", "fr": "Lancer au démarrage de Windows" }, "default": false },
    { "id": "theme", "type": "choice", "label": { "en": "Theme", "fr": "Thème" }, "default": "dark",
      "choices": [ { "value": "dark", "label": { "en": "Dark", "fr": "Sombre" } }, { "value": "light", "label": { "en": "Light", "fr": "Clair" } } ] },
    { "id": "port", "type": "int", "label": { "en": "Local server port", "fr": "Port du serveur local" }, "default": 8080, "min": 1024, "max": 65535, "page": "advanced" }
  ],
  "option_pages": [ { "id": "advanced", "title": { "en": "Advanced", "fr": "Avancé" }, "collapsed": true } ],
  "prerequisites": [
    { "id": "demo-tool", "min_version": "3.0", "reason": { "en": "Used to render the previews", "fr": "Sert au rendu des aperçus" },
      "definition": { "name": "Demo Tool", "detect": [ { "type": "registry", "key": "HKCU/Software/DemoTool", "value": "Version" } ],
                      "source": { "type": "url", "url": "$toolUrl" }, "verify": { "sha256": "$toolSha" },
                      "install": { "requires_admin": true } } }
  ],
  "integration": {
    "shortcuts": [
      { "location": "start_menu", "name": "{app.name}", "target": "{install_dir}/DemoApp.exe" },
      { "location": "desktop", "name": "{app.name}", "target": "{install_dir}/DemoApp.exe", "option": "desktop_shortcut" }
    ]
  },
  "update": { "channels": ["stable", "beta"] },
  "signing": { "publisher_key": "$k" }
}
"@ | Set-Content -Encoding utf8 $manifest

function New-Package([string] $Version) {
    $pkg = Join-Path $WorkDir "pkg-$Version"
    New-Item -ItemType Directory -Force (Join-Path $pkg 'examples'), (Join-Path $pkg 'plugins') | Out-Null
    Copy-Item $SampleApp (Join-Path $pkg 'DemoApp.exe')
    Set-Content (Join-Path $pkg 'readme.txt') "Demo App $Version"
    Set-Content (Join-Path $pkg 'examples\hello.demo') 'hello'
    Set-Content (Join-Path $pkg 'plugins\extra.dll') 'plugin'
    $zip = Join-Path $WorkDir "DemoApp-$Version-win-x64.zip"
    Compress-Archive -Path (Join-Path $pkg '*') -DestinationPath $zip
    return $zip
}
$zip100 = New-Package '1.0.0'
$zip110 = New-Package '1.1.0'

# --- pack --------------------------------------------------------------------------------------
Write-Host "pack"
$setup = Join-Path $WorkDir 'DemoApp-1.0.0-win-x64-setup.exe'
$r = & $Cli --json pack --manifest $manifest --payload $zip100 --version 1.0.0 --out $setup | Select-Object -Last 1 | ConvertFrom-Json
Check ($LASTEXITCODE -eq 0 -and (Test-Path $setup)) "offline setup built ($([math]::Round((Get-Item $setup).Length / 1MB, 1)) MB)"
$web = Join-Path $WorkDir 'DemoApp-win-x64-websetup.exe'
& $Cli --json pack --manifest $manifest --online --version 1.0.0 --out $web | Out-Null
Check ($LASTEXITCODE -eq 0 -and (Get-Item $web).Length -lt (Get-Item $setup).Length) "online setup built (smaller, no package inside)"
$setup110 = Join-Path $WorkDir 'DemoApp-1.1.0-win-x64-setup.exe'
& $Cli --json pack --manifest $manifest --payload $zip110 --version 1.1.0 --out $setup110 | Out-Null

# --- install (every page) ----------------------------------------------------------------------
Write-Host "install wizard"
$code = Run-Gui $setup @('--lang', $Lang, '--capture-dir', (Join-Path $shots '1-install'))
Check ($code -eq 0) "setup installs through the wizard (code $code)"
Check (Test-Path (Join-Path $installDir 'DemoApp.exe')) "application installed"
Check ((Get-ItemProperty 'HKCU:\Software\CyInstaller-Sandbox\HKCU\Software\DemoTool' -ErrorAction SilentlyContinue).Version -eq '3.2.1') "prerequisite installed through the plan"
Check ((Test-Path (Join-Path $installDir '_cyinstall\cyinstall-ui.exe')) -and (Get-Item (Join-Path $installDir '_cyinstall\cyinstall-ui.exe')).Length -lt 8MB) "clean engine copy in _cyinstall (not the setup with its package)"
Check ((Get-ChildItem (Join-Path $shots '1-install') -Filter *.png).Count -ge 8) "a screenshot of every page"

# --- maintenance -------------------------------------------------------------------------------
Write-Host "maintenance"
$code = Run-Gui $setup @('--lang', $Lang, '--capture-dir', (Join-Path $shots '2-modify'), '--choice', 'modify')
Check ($code -eq 0) "modify from the setup (code $code)"
Remove-Item (Join-Path $installDir 'readme.txt')
# Without the setup, repair downloads the package of the installed version from its release.
$rel100 = Join-Path $env:CYI_RELEASES_DIR 'MrMybal\DemoApp\v1.0.0'
New-Item -ItemType Directory -Force $rel100 | Out-Null
Copy-Item $zip100 $rel100
$code = Run-Gui (Join-Path $installDir '_cyinstall\cyinstall-ui.exe') @('maintenance', '--app', $appId, '--lang', $Lang, '--capture-dir', (Join-Path $shots '3-repair'), '--choice', 'repair')
Start-Sleep -Seconds 4   # relocated copy does the work
$deadline = (Get-Date).AddSeconds(60)
while ((Get-Process cyinstall-ui -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
Check (Test-Path (Join-Path $installDir 'readme.txt')) "repair from the installed engine (relocated) restored the file"

# --- update window -----------------------------------------------------------------------------
Write-Host "update window"
$rel = Join-Path $env:CYI_RELEASES_DIR 'MrMybal\DemoApp\v1.1.0'
New-Item -ItemType Directory -Force $rel | Out-Null
Copy-Item $zip110 $rel
Copy-Item $manifest (Join-Path $rel 'cyinstaller.json')
@"
# Changelog

## [1.1.0] - 2026-11-24
<!-- cyinstaller: severity=recommended security=true -->
### Added
- **Export** to PDF and PNG.
- New *dark* theme.

### Fixed
- Crash when opening large projects.

## [1.0.0] - 2026-10-01
- First release.
"@ | Set-Content -Encoding utf8 (Join-Path $WorkDir 'CHANGELOG.md')
& $Cli --json release-manifest --manifest $manifest --changelog (Join-Path $WorkDir 'CHANGELOG.md') --version 1.1.0 --assets $rel | Out-Null
& $Cli --json sign (Join-Path $rel 'update.json') --key (Join-Path $keys 'publisher.key') | Out-Null
$code = Run-Gui (Join-Path $installDir '_cyinstall\cyinstall-ui.exe') @('update', 'ui', '--app', $appId, '--lang', $Lang, '--capture-dir', (Join-Path $shots '4-update'))
$deadline = (Get-Date).AddSeconds(90)
while ((Get-Process cyinstall-ui -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
Start-Sleep -Seconds 1
$receipt = Get-Content (Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId\receipt.json") -Raw | ConvertFrom-Json
Check ($receipt.version -eq '1.1.0') "update window installed 1.1.0"

& $Cli --json rollback --app $appId | Out-Null
Start-Sleep -Seconds 3
$code = Run-Gui $setup110 @('--lang', $Lang, '--capture-dir', (Join-Path $shots '5-upgrade'), '--choice', 'upgrade')
$receipt = Get-Content (Join-Path $sandbox "LocalAppData\CyInstaller\apps\$appId\receipt.json") -Raw | ConvertFrom-Json
Check ($code -eq 0 -and $receipt.version -eq '1.1.0') "a newer offline setup updates without network (code $code)"

# --- uninstall ---------------------------------------------------------------------------------
Write-Host "uninstall"
$code = Run-Gui $setup110 @('--lang', $Lang, '--capture-dir', (Join-Path $shots '6-uninstall'), '--choice', 'clean')
Start-Sleep -Seconds 4
Check ($code -eq 0 -and -not (Test-Path (Join-Path $installDir 'DemoApp.exe'))) "complete uninstallation from the setup (code $code)"

Write-Host "silent setup"
$code = Run-Gui $setup @('--silent', '--install-prereqs', '--set', 'theme=light')
Check ($code -eq 0 -and (Test-Path (Join-Path $installDir 'DemoApp.exe'))) "silent setup installs without a window (code $code)"
& $Cli --json uninstall --app $appId --clean --yes | Out-Null

# A prerequisite that needs a restart before the installation: the wizard stops, and the same setup
# starts again at the next sign-in with the answers given, straight to the installation.
Write-Host "restart before continuing"
$tool2 = Join-Path $WorkDir 'tool2-setup.cmd'
"@reg add `"HKCU\Software\CyInstaller-Sandbox\HKCU\Software\DemoTool2`" /v Version /d 1.0 /f >nul`r`n@exit /b 0" | Set-Content -Encoding ascii $tool2
$doc = Get-Content $manifest -Raw | ConvertFrom-Json
$doc.app.id = 'mrmybal.rebootdemo'
$doc.app.name = 'Reboot Demo'
$doc.app.PSObject.Properties.Remove('icon')
$doc.app.PSObject.Properties.Remove('license')
$p = $doc.prerequisites[0]
$p.id = 'demo-tool2'
$p.PSObject.Properties.Remove('min_version')
$p.definition.name = 'Demo Tool 2'
$p.definition.detect[0].key = 'HKCU/Software/DemoTool2'
$p.definition.source.url = 'file:///' + ($tool2 -replace '\\', '/')
$p.definition.verify.sha256 = (Get-FileHash $tool2 -Algorithm SHA256).Hash.ToLower()
$p.definition.install | Add-Member -NotePropertyName 'reboot_before_continue' -NotePropertyValue $true
$rebootManifest = Join-Path $cyi 'reboot.json'
$doc | ConvertTo-Json -Depth 20 | Set-Content -Encoding utf8 $rebootManifest
$rebootSetup = Join-Path $WorkDir 'RebootDemo-1.0.0-win-x64-setup.exe'
& $Cli --json pack --manifest $rebootManifest --payload $zip100 --version 1.0.0 --out $rebootSetup | Out-Null
$rebootDir = Join-Path $sandbox 'LocalAppData\Programs\Reboot Demo'
$code = Run-Gui $rebootSetup @('--lang', $Lang, '--capture-dir', (Join-Path $shots '7-restart'))
Check ($code -eq 101 -and -not (Test-Path $rebootDir)) "the wizard stops after the prerequisite that needs a restart (code $code)"
$runOnce = 'HKCU:\Software\CyInstaller-Sandbox\HKCU\Software\Microsoft\Windows\CurrentVersion\RunOnce'
$command = (Get-ItemProperty $runOnce -ErrorAction SilentlyContinue).'CyInstaller mrmybal.rebootdemo'
$answers = Join-Path $sandbox 'LocalAppData\CyInstaller\resume\mrmybal.rebootdemo\answers.json'
$script  = Join-Path $sandbox 'LocalAppData\CyInstaller\resume\CyInstaller-mrmybal.rebootdemo.cmd'
$started = if (Test-Path $script) { Get-Content $script -Raw } else { "$command" }
Check ((Test-Path $answers) -and $started -like "*RebootDemo-1.0.0-win-x64-setup.exe*--resume-install*answers.json*") "RunOnce starts the same setup with the answers"
Check ((Get-Content $answers -Raw | ConvertFrom-Json).after_restart -eq $true) "the answers say it is the run after the restart"
Remove-ItemProperty $runOnce -Name 'CyInstaller mrmybal.rebootdemo' -ErrorAction SilentlyContinue   # done by Windows
cmd /d /s /c "$command" | Out-Null
$receipt = Join-Path $sandbox 'LocalAppData\CyInstaller\apps\mrmybal.rebootdemo\receipt.json'
for ($i = 0; $i -lt 120 -and -not (Test-Path $receipt); $i++) { Start-Sleep -Milliseconds 500 }
Get-Process | Where-Object { $_.Path -eq $rebootSetup } | Wait-Process -Timeout 60 -ErrorAction SilentlyContinue
Check ((Test-Path (Join-Path $rebootDir 'DemoApp.exe')) -and (Test-Path $receipt)) "the setup started at sign-in installs the application"
Check (-not (Test-Path (Split-Path $answers))) "the answers are deleted once used"
& $Cli --json uninstall --app 'mrmybal.rebootdemo' --clean --yes | Out-Null

Start-Sleep -Seconds 3
if (Test-Path 'HKCU:\Software\CyInstaller-Sandbox') { Remove-Item 'HKCU:\Software\CyInstaller-Sandbox' -Recurse -Force }
Remove-Item Env:\CYI_SANDBOX, Env:\CYI_TEST_NO_ELEVATION, Env:\CYI_RELEASES_DIR
Write-Host "screenshots: $shots"
if ($script:failures -gt 0) { Write-Host "$($script:failures) check(s) failed" -ForegroundColor Red; exit 1 }
Write-Host "all checks passed" -ForegroundColor Green
exit 0
