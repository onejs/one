# installs One the way a user does, in Windows PowerShell and from the running site, then
# upgrades it while it runs
param(
  [Parameter(Mandatory)][string]$Release,
  [Parameter(Mandatory)][string]$Site,
  [Parameter(Mandatory)][string]$Old,
  [Parameter(Mandatory)][string]$New
)
$ErrorActionPreference = 'Stop'
$env:ONE_CLI_ORIGIN = ([Uri]$Release).AbsoluteUri
$cli = Join-Path $env:USERPROFILE '.local\bin\one.exe'

# a new terminal reads its PATH from the registry
function New-Terminal([string]$Command) {
  $path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
  $saved = $env:Path
  $env:Path = $path
  try { powershell -NoProfile -Command $Command }
  finally { $env:Path = $saved }
  if ($LASTEXITCODE -ne 0) { throw "'$Command' exited $LASTEXITCODE" }
}
function Assert-Version($Expected) {
  $actual = New-Terminal 'one --version'
  if ($actual -ne "one v$Expected") { throw "expected one v$Expected in a new terminal, got '$actual'" }
  Write-Host "PASS a new terminal runs one v$Expected"
}

$before = (Get-Item HKCU:\Environment).GetValueKind('Path')
$env:ONE_VERSION = $Old
irm "$Site/install.ps1" | iex
Remove-Item Env:ONE_VERSION
Assert-Version $Old
Write-Host "user PATH kind: $before, then $((Get-Item HKCU:\Environment).GetValueKind('Path'))"

New-Terminal 'one upgrade --check'
New-Terminal 'one upgrade'
Assert-Version $New
if (-not (Test-Path "$cli.old")) { throw 'one upgrade kept no one.exe.old' }
New-Terminal "one upgrade --to $Old"
Assert-Version $Old

# installing again over an existing copy, and leaving PATH alone the second time
irm "$Site/install.ps1" | iex
Assert-Version $New
$entries = @([Environment]::GetEnvironmentVariable('Path', 'User') -split ';' | Where-Object { $_ -eq (Split-Path $cli) })
if ($entries.Count -ne 1) { throw "the user PATH names One's folder $($entries.Count) times" }
$left = Get-ChildItem (Split-Path $cli) | ForEach-Object Name
if (Compare-Object $left @('one.exe', 'one.exe.old')) { throw "unexpected files beside one.exe: $left" }
Write-Host 'PASS install, upgrade, downgrade and reinstall'
