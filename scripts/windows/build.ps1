param(
  [Parameter(Mandatory)][string]$Output,
  [Parameter(Mandatory)][ValidateSet('deps', 'skia', 'core', 'host')][string]$Stage
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Llvm.Clang -property installationPath
if (-not $vs) { throw 'Visual Studio with clang-cl is required' }
Write-Host "Visual Studio: $vs"
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
  if ($_ -match '^([A-Za-z_][A-Za-z0-9_]*)=(.*)$') {
    [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
  }
}
$env:PEACH_WINDOWS_LLVM = "$vs\VC\Tools\Llvm\x64"
$env:Path = "$env:PEACH_WINDOWS_LLVM\bin;$env:Path"
$skia = (Resolve-Path 'packages/peach-engine/skia').Path
$build = 'packages/peach-engine/core-abi/windows/build.ts'

if ($Stage -eq 'deps') {
  $env:GIT_SYNC_DEPS_PATH = "$skia/DEPS"
  $env:GIT_SYNC_DEPS_SKIP_EMSDK = '1'
  python "$env:RUNNER_TEMP/skia-git-sync-deps"
  return
}
if ($Stage -eq 'skia') {
  bun $build skia --skia $skia --out $Output
  return
}
if ($Stage -eq 'core') {
  $env:PEACH_CLOSURE_SKIA = $skia
  $env:PEACH_CLOSURE_LIBS = Join-Path $Output 'skia'
  $env:PEACH_CLOSURE_OUT = Join-Path $Output 'core'
  bun packages/peach-engine/core-abi/closure/build.ts native library
  return
}
$node = "$env:RUNNER_TEMP/node-v24.22.3"
$release = 'https://nodejs.org/dist/v24.22.3'
Invoke-WebRequest "$release/node-v24.22.3-headers.tar.gz" -OutFile "$env:RUNNER_TEMP/node-headers.tgz"
tar -xf "$env:RUNNER_TEMP/node-headers.tgz" -C $env:RUNNER_TEMP
Invoke-WebRequest "$release/win-x64/node.lib" -OutFile "$node/node.lib"
bun $build host --skia $skia --out $Output --node-api $node --runtime-out "$env:RUNNER_TEMP/one-windows-runtime"
