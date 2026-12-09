# Installs the .exe silently on the CI runner, checks everything landed, then uninstalls it and checks it is gone.
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..\..')
$exe = (Get-Content build-installer-win\exe-name.txt).Trim()
$p = Start-Process -FilePath ".\$exe" -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/LOG=install.log' -Wait -PassThru
if ($p.ExitCode -ne 0) { Get-Content install.log -Tail 40; exit 1 }
$vst = "${env:CommonProgramFiles}\VST3\Leviathan.vst3"
$app = "${env:ProgramFiles}\Castle Danger Music Company"
$fail = 0
$bin = Get-ChildItem "$vst\Contents\x86_64-win" -Filter *.vst3 -ErrorAction SilentlyContinue
if (-not $bin) { Write-Host "::error::$vst\Contents\x86_64-win\*.vst3 missing"; $fail = 1 } else { "VST3: $($bin.FullName) ($($bin.Length) bytes)" }
foreach ($g in 'Leviathan - controls.txt', 'Leviathan - third-party notices.txt') {
  if (-not (Test-Path "$app\Guides\$g")) { Write-Host "::error::$g missing"; $fail = 1 }
}
Get-ChildItem $app -Recurse | Format-Table FullName
$un = Get-ChildItem "$app\Uninstall\Leviathan" -Filter 'unins*.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $un) { Write-Host '::error::uninstaller missing'; exit 1 }
Start-Process -FilePath $un.FullName -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART' -Wait
for ($i = 0; $i -lt 60 -and (Test-Path $vst); $i++) { Start-Sleep 1 }   # the uninstaller hands off to a copy of itself
if (Test-Path $vst) { Write-Host '::error::uninstall left Leviathan.vst3 behind'; $fail = 1 } else { 'uninstall: OK' }
exit $fail
