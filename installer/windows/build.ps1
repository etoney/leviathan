# Builds the unsigned Windows installer: Leviathan-v<version>-Windows-installer.exe (Inno Setup).
# Run on Windows after the Release VST3 build. Usage: pwsh installer/windows/build.ps1
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..\..')
$ver = (Select-String -Path CMakeLists.txt -Pattern '^project\(LEVIATHAN VERSION ([0-9.]+)\)').Matches[0].Groups[1].Value
if (-not $ver) { throw 'no version in CMakeLists.txt' }
if (-not (Test-Path 'build\Leviathan_artefacts\Release\VST3\Leviathan.vst3')) { Write-Host '::error::Leviathan.vst3 is missing: build Leviathan_VST3 first'; exit 1 }
$iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
if (-not (Test-Path $iscc)) { choco install innosetup -y --no-progress | Out-Null }
& $iscc /Q "/DAppVer=$ver" installer\windows\installer.iss
if ($LASTEXITCODE -ne 0) { exit 1 }
$exe = "Leviathan-v$ver-Windows-installer.exe"
Copy-Item "build-installer-win\$exe" . -Force
Set-Content build-installer-win\exe-name.txt $exe
Get-Item $exe | Format-Table Name, Length
