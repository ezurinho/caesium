# Builds caesium-<version>-setup.exe with the IExpress packer that ships with
# Windows. No prompts, no interactive steps: stage the built binaries, write a
# SED, let iexpress.exe /N /Q pack them, optionally run the installer silently
# into a throwaway folder and check the result.
#
#   pwsh -File scripts/make-installer.ps1 -Verify
#
# The installer is per-user: it copies the app to %LOCALAPPDATA%\Caesium,
# writes a Start Menu shortcut and a per-user uninstall entry, and opens the
# app. Run it with /Q for a silent install (no window, no launch).

[CmdletBinding()]
param(
    [string]$Version,
    [string]$Configuration = 'Release',
    [string]$BuildDir = '',
    [string]$OutputDir = '',
    [switch]$Verify
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if (-not $Version) {
    $cmake = Join-Path $root 'CMakeLists.txt'
    $match = Select-String -Path $cmake -Pattern 'project\(caesium VERSION ([0-9]+\.[0-9]+\.[0-9]+)' | Select-Object -First 1
    if (-not $match) { throw "Could not read the version from $cmake" }
    $Version = $match.Matches[0].Groups[1].Value
}
if (-not $BuildDir) { $BuildDir = Join-Path $root 'build' }
if (-not $OutputDir) { $OutputDir = Join-Path $root 'dist' }

$bin = Join-Path $BuildDir "bin/$Configuration"
$required = @('caesium.exe', 'caesium-core.dll', 'caesium-sandbox.exe')
foreach ($name in $required) {
    $path = Join-Path $bin $name
    if (-not (Test-Path $path)) {
        throw "Missing $path. Build first: cmake --build build --config $Configuration"
    }
}

$stage = Join-Path $OutputDir "stage-$Version"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null

foreach ($name in $required) { Copy-Item (Join-Path $bin $name) (Join-Path $stage $name) }
Copy-Item (Join-Path $root 'caesium-signatures.json') $stage
Copy-Item (Join-Path $root 'LICENSE') $stage
Copy-Item (Join-Path $root 'README.md') $stage
Copy-Item (Join-Path $root 'docs/limitations.md') (Join-Path $stage 'limitations.md')
Get-ChildItem (Join-Path $root 'scripts') -Filter '*.lua' | ForEach-Object {
    Copy-Item $_.FullName (Join-Path $stage $_.Name)
}

# Installer scripts; the install script records the version in installed.txt.
$installerSrc = Join-Path $PSScriptRoot 'installer'
$installText = (Get-Content (Join-Path $installerSrc 'install.cmd') -Raw).Replace('@CAESIUM_VERSION@', $Version)
[System.IO.File]::WriteAllText((Join-Path $stage 'install.cmd'), $installText, [System.Text.Encoding]::ASCII)
Copy-Item (Join-Path $installerSrc 'run.vbs') $stage
Copy-Item (Join-Path $installerSrc 'uninstall.cmd') $stage

$payload = @(Get-ChildItem $stage -File | Sort-Object Name)
$target = Join-Path $OutputDir "caesium-$Version-setup.exe"
if (Test-Path $target) { Remove-Item -Force $target }

$sed = New-Object System.Text.StringBuilder
[void]$sed.AppendLine('[Version]')
[void]$sed.AppendLine('Class=IEXPRESS')
[void]$sed.AppendLine('SEDVersion=3')
[void]$sed.AppendLine('[Options]')
[void]$sed.AppendLine('PackagePurpose=InstallApp')
[void]$sed.AppendLine('ShowInstallProgramWindow=0')
[void]$sed.AppendLine('HideExtractAnimation=1')
[void]$sed.AppendLine('UseLongFileName=1')
[void]$sed.AppendLine('InsideCompressed=0')
[void]$sed.AppendLine('CAB_FixedSize=0')
[void]$sed.AppendLine('CAB_ResvCodeSigning=0')
[void]$sed.AppendLine('RebootMode=N')
[void]$sed.AppendLine('InstallPrompt=')
[void]$sed.AppendLine('DisplayLicense=')
[void]$sed.AppendLine('FinishMessage=')
[void]$sed.AppendLine("TargetName=$target")
[void]$sed.AppendLine("FriendlyName=Caesium $Version Setup")
[void]$sed.AppendLine('AppLaunched=wscript.exe //nologo run.vbs')
[void]$sed.AppendLine('PostInstallCmd=<None>')
[void]$sed.AppendLine('AdminQuietInstCmd=wscript.exe //nologo run.vbs --no-launch')
[void]$sed.AppendLine('UserQuietInstCmd=wscript.exe //nologo run.vbs --no-launch')
[void]$sed.AppendLine('SourceFiles=SourceFiles')
[void]$sed.AppendLine('[Strings]')
for ($i = 0; $i -lt $payload.Count; $i++) {
    [void]$sed.AppendLine("FILE$i=`"$($payload[$i].Name)`"")
}
[void]$sed.AppendLine('[SourceFiles]')
[void]$sed.AppendLine("SourceFiles0=$stage\")
[void]$sed.AppendLine('[SourceFiles0]')
for ($i = 0; $i -lt $payload.Count; $i++) {
    [void]$sed.AppendLine("%FILE$i%=")
}
$sedPath = Join-Path $OutputDir "caesium-$Version.sed"
[System.IO.File]::WriteAllText($sedPath, $sed.ToString(), [System.Text.Encoding]::ASCII)

$iexpress = Join-Path $env:SystemRoot 'System32/iexpress.exe'
if (-not (Test-Path $iexpress)) { throw "iexpress.exe not found under $env:SystemRoot\System32" }
$iexpress = (Resolve-Path $iexpress).Path
$packer = Start-Process -FilePath $iexpress -ArgumentList '/N', '/Q', $sedPath -Wait -PassThru -WindowStyle Hidden
if ($packer.ExitCode -ne 0) { throw "iexpress.exe failed with exit code $($packer.ExitCode)" }
if (-not (Test-Path $target)) { throw "iexpress.exe did not write $target" }
$setup = Get-Item $target
Write-Host "installer: $($setup.FullName) ($([math]::Round($setup.Length / 1KB)) KiB, version $Version)"

if ($Verify) {
    $probe = Join-Path ([System.IO.Path]::GetTempPath()) ("caesium-installer-check-" + [guid]::NewGuid().ToString('N'))
    $installDir = Join-Path $probe 'app'
    $appData = Join-Path $probe 'appdata'
    New-Item -ItemType Directory -Force -Path $appData | Out-Null
    $env:CAESIUM_INSTALL_DIR = $installDir
    $env:APPDATA = $appData
    $env:LOCALAPPDATA = $probe
    try {
        $run = Start-Process -FilePath $target -ArgumentList '/Q' -Wait -PassThru -WindowStyle Hidden
        if ($run.ExitCode -ne 0) { throw "silent install failed with exit code $($run.ExitCode)" }
        foreach ($name in @('caesium.exe', 'caesium-core.dll', 'caesium-sandbox.exe', 'uninstall.cmd', 'scripts/hello.lua')) {
            $path = Join-Path $installDir $name
            if (-not (Test-Path $path)) { throw "silent install did not place $name" }
        }
        $marker = (Get-Content (Join-Path $installDir 'installed.txt') -Raw).Trim()
        if ($marker -ne $Version) { throw "installed.txt says '$marker', expected '$Version'" }
        $shortcut = Join-Path $appData 'Microsoft/Windows/Start Menu/Programs/Caesium.lnk'
        if (-not (Test-Path $shortcut)) { throw "Start Menu shortcut was not created" }
        Write-Host "verify: silent install wrote $((Get-ChildItem $installDir -Recurse -File).Count) files, shortcut and version marker"
        & (Join-Path $installDir 'uninstall.cmd') | Out-Null
        Start-Sleep -Seconds 2
        if (Test-Path (Join-Path $installDir 'caesium.exe')) { throw "uninstall left caesium.exe behind" }
        if (Test-Path $shortcut) { throw "uninstall left the Start Menu shortcut behind" }
        Write-Host "verify: uninstall removed the files and the shortcut"
    } finally {
        Remove-Item Env:CAESIUM_INSTALL_DIR -ErrorAction SilentlyContinue
        Remove-Item Env:APPDATA -ErrorAction SilentlyContinue
        Remove-Item Env:LOCALAPPDATA -ErrorAction SilentlyContinue
        if (Test-Path $probe) { Remove-Item -Recurse -Force $probe -ErrorAction SilentlyContinue }
        if (Test-Path $installDir) { Remove-Item -Recurse -Force $installDir -ErrorAction SilentlyContinue }
    }
}
