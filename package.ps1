# Packs build\noi_*.aex into dist\noi-effects-setup.exe (IExpress, built into Windows) and
# dist\noi-effects.zip. Run build.bat first.
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$aex = Get-ChildItem "$root\build\noi_*.aex"
if (-not $aex) { throw 'No build\noi_*.aex found. Run build.bat first.' }

$dist = Join-Path $root 'dist'
$stage = Join-Path $dist 'staging'
if (Test-Path $dist) { Remove-Item "$dist\*" -Recurse -Force }  # contents only: the folder may be open in Explorer
New-Item -ItemType Directory $stage -Force | Out-Null
$files = @($aex.FullName) + "$root\installer\install.cmd", "$root\installer\uninstall.cmd"
Copy-Item $files $stage

# IExpress directive file: extract to a temp folder, run install.cmd, then clean up.
$names = Get-ChildItem $stage | ForEach-Object Name
$strings = for ($i = 0; $i -lt $names.Count; $i++) { "FILE$i=`"$($names[$i])`"" }
$entries = for ($i = 0; $i -lt $names.Count; $i++) { "%FILE$i%=" }
$exe = Join-Path $dist 'noi-effects-setup.exe'
$sed = Join-Path $dist 'noi.sed'
@"
[Version]
Class=IEXPRESS
SEDVersion=3
[Options]
PackagePurpose=InstallApp
ShowInstallProgramWindow=0
HideExtractAnimation=1
UseLongFileName=1
InsideCompressed=0
CAB_FixedSize=0
CAB_ResvCodeSigning=0
RebootMode=N
InstallPrompt=%InstallPrompt%
DisplayLicense=%DisplayLicense%
FinishMessage=%FinishMessage%
TargetName=%TargetName%
FriendlyName=%FriendlyName%
AppLaunched=%AppLaunched%
PostInstallCmd=%PostInstallCmd%
AdminQuietInstCmd=%AdminQuietInstCmd%
UserQuietInstCmd=%UserQuietInstCmd%
SourceFiles=SourceFiles
[Strings]
InstallPrompt=
DisplayLicense=
FinishMessage=
TargetName=$exe
FriendlyName=noi effects
AppLaunched=cmd /c install.cmd
PostInstallCmd=<None>
AdminQuietInstCmd=
UserQuietInstCmd=
$($strings -join "`r`n")
[SourceFiles]
SourceFiles0=$stage\
[SourceFiles0]
$($entries -join "`r`n")
"@ | Set-Content -Encoding ascii $sed

# No quotes around the .sed path: IExpress rejects a quoted one. Paths with spaces aren't supported.
if ($sed -match ' ') { throw "IExpress can't take a path with spaces: $sed" }
Start-Process "$env:windir\System32\iexpress.exe" -ArgumentList '/N', '/Q', $sed -Wait
if (-not (Test-Path $exe)) { throw 'IExpress did not produce the installer.' }

Compress-Archive -Path "$stage\*" -DestinationPath (Join-Path $dist 'noi-effects.zip') -Force
Remove-Item $stage -Recurse -Force
Remove-Item $sed
Get-ChildItem $dist | ForEach-Object { '{0}  {1:N0} KB' -f $_.Name, ($_.Length / 1KB) }
