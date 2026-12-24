# an app with a package.json and packages from npm, on a PATH without Git's sh
param([Parameter(Mandatory)][string]$One, [Parameter(Mandatory)][string]$Framework)
$env:Path = ($env:Path -split ';' | Where-Object { $_ -notmatch '\\Git\\|msys|mingw|cygwin' }) -join ';'
Write-Host "PROBE sh on PATH: $([bool](Get-Command sh -ErrorAction SilentlyContinue)), git: $([bool](Get-Command git -ErrorAction SilentlyContinue))"
# where the installer puts one.exe
$bin = Join-Path $env:USERPROFILE '.local\bin'
New-Item -ItemType Directory -Force $bin | Out-Null
Copy-Item $One (Join-Path $bin 'one.exe')
$failed = 0
function Try-Step($Name, [scriptblock]$Run) {
  $watch = [Diagnostics.Stopwatch]::StartNew()
  $global:LASTEXITCODE = 0
  $output = & $Run 2>&1 | Out-String
  $ok = $LASTEXITCODE -eq 0
  if (-not $ok) { $script:failed++ }
  Write-Host "PROBE $(if ($ok) { 'PASS' } else { 'FAIL' }) $Name ($($watch.ElapsedMilliseconds) ms)"
  if (-not $ok) { ($output -split "`r?`n") | Where-Object { $_.Trim() } | Select-Object -First 25 | ForEach-Object { Write-Host "PROBE   $_" } }
}
$app = Join-Path $env:RUNNER_TEMP 'npm-app'
Try-Step 'one create --framework' { & $One create $app --framework "file:$($Framework -replace '\\', '/')" }
Set-Location $app
Try-Step 'npm install' { npm install --no-audit --no-fund zustand @tanstack/react-query react-native-svg }
Try-Step 'npm run check' { npm run check }
Try-Step 'npx one --version' { npx one --version }
Try-Step 'bun run check' { bun run check }

# a package shipped the way React Native libraries are: an image, a worklet and css beside its code
$library = Join-Path $app 'node_modules/asset-library'
New-Item -ItemType Directory -Force $library | Out-Null
'{"name":"asset-library","version":"1.0.0","type":"module","main":"index.js","types":"index.d.ts"}' | Set-Content "$library/package.json"
"export declare const image: string; export declare function double(value: number): number; export declare function Badge(): import('react').ReactNode" | Set-Content "$library/index.d.ts"
@'
import { createElement } from 'react'
import picture from './picture.png'
import './badge.css'
export const image = picture
export function double(value) { 'worklet'; return value * 2 }
export function Badge() { return createElement('p', { className: 'asset-badge' }, 'Badge ' + double(21)) }
'@ | Set-Content "$library/index.js"
'.asset-badge { color: rgb(1, 2, 3); }' | Set-Content "$library/badge.css"
[IO.File]::WriteAllBytes("$library/picture.png", [Convert]::FromBase64String('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=='))
@'
import { create } from 'zustand'
import { QueryClient, QueryClientProvider } from '@tanstack/react-query'
import { Badge, image } from 'asset-library'
const useCount = create<{ count: number }>(() => ({ count: 7 }))
const client = new QueryClient()
export default function Index() {
  const count = useCount((state) => state.count)
  return (
    <QueryClientProvider client={client}>
      <h1>Packages</h1>
      <p>{`Store ${count}`}</p>
      <Badge />
      <img src={image} alt="library picture" style={{ width: 20, height: 20 }} />
    </QueryClientProvider>
  )
}
'@ | Set-Content "$app/routes/index.tsx"
"export default { app: { name: 'Packages' }, native: { app: {} } }" | Set-Content one.config.ts
Try-Step 'one check with packages' { & $One check }
Try-Step 'one build with packages' { & $One build }
Try-Step 'one build --target windows with packages' { & $One build --target windows }
$bundle = Join-Path $app '.one/native/windows/app.js'
if (Test-Path $bundle) {
  $code = Get-Content -Raw $bundle
  Write-Host "PROBE native bundle: badge $($code.Contains('Badge ')), css $($code.Contains('asset-badge')), image $($code.Contains('iVBORw0KGgo') -or $code.Contains('picture'))"
}
# a folder with a space, as most Windows user folders have
$spaced = Join-Path $env:RUNNER_TEMP 'My Projects/first app'
New-Item -ItemType Directory -Force (Split-Path $spaced) | Out-Null
Try-Step 'one create in a folder with spaces' { & $One create $spaced }
Set-Location $spaced
Try-Step 'one check in a folder with spaces' { & $One check }
Try-Step 'one build in a folder with spaces' { & $One build }
Try-Step 'one build --target windows in a folder with spaces' { & $One build --target windows }
Write-Host "PROBE failed: $failed"
if ($failed) { exit 1 }
exit 0
