# installs the published One the way a user does, with only Windows on the path, and makes,
# checks, develops and builds an app with it
param(
  [Parameter(Mandatory)][string]$Version,
  [Parameter(Mandatory)][string]$App
)
$ErrorActionPreference = 'Stop'
function Invoke-One {
  Write-Host "> one $args"
  one @args
  if ($LASTEXITCODE -ne 0) { throw "one $args exited $LASTEXITCODE" }
}

$windows = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
$env:Path = $windows
irm https://onestack.dev/install.ps1 | iex

# a new terminal takes One's folder from the user's PATH in the registry
$env:Path = "$windows;" + [Environment]::GetEnvironmentVariable('Path', 'User')
foreach ($tool in 'node', 'bun', 'git') { if (Get-Command $tool -ErrorAction SilentlyContinue) { throw "$tool is on the path" } }
$installed = one --version
if ($installed -ne "one v$Version") { throw "expected one v$Version, got '$installed'" }
Write-Host "PASS installed $installed"

Invoke-One create $App
Copy-Item "$PSScriptRoot/app-page.tsx" "$App/routes/index.tsx"
Set-Location $App
"export default { app: { name: 'Installed App' }, native: { app: {} }, web: { defaultRenderMode: 'ssg' } }" | Set-Content one.config.ts
Invoke-One check
Write-Host 'PASS one check'

$log = "$env:RUNNER_TEMP\dev.log"
$server = Start-Process one.exe -ArgumentList 'dev', '--port', '8788' -PassThru -WindowStyle Hidden -RedirectStandardOutput $log -RedirectStandardError "$log.err"
try {
  $page = ''
  for ($try = 0; $try -lt 60 -and -not $page; $try++) {
    try { $page = (Invoke-WebRequest -UseBasicParsing http://127.0.0.1:8788/).Content }
    catch { if ($server.HasExited) { break }; Start-Sleep -Milliseconds 500 }
  }
  if ($page -notmatch 'Installed One app') { throw 'one dev did not serve the page' }
} finally {
  if (-not $server.HasExited) { taskkill /T /F /PID $server.Id | Out-Null }
  Get-Content $log, "$log.err" -ErrorAction SilentlyContinue | Select-Object -Last 20
}
Write-Host 'PASS one dev'

Invoke-One build
Write-Host 'PASS one build'
Invoke-One build --target windows
Write-Host 'PASS one build --target windows'
