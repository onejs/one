# closes a WebView app while WebView2 is frozen in its start and counts the processes that never leave
param([Parameter(Mandatory)][string]$HostDirectory, [Parameter(Mandatory)][string]$Bundle)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Closing {
  [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)] public static extern IntPtr FindWindowW(IntPtr cls, string title);
  [DllImport("ntdll.dll")] public static extern int NtSuspendProcess(IntPtr process);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
}
'@
$cdb = Get-Item 'C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe' -ErrorAction SilentlyContinue
$dumped = $false
$hung = 0
foreach ($delay in 200, 200, 1000, 1000, 5000, 5000) {
  $title = "Closing $([Guid]::NewGuid().ToString('N'))"
  $app = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru -ArgumentList "`"$title`"", '--software', '--app', "`"$Bundle`"" -RedirectStandardOutput "$env:RUNNER_TEMP\closing.log" -RedirectStandardError "$env:RUNNER_TEMP\closing.err"
  $null = $app.Handle
  $window = [IntPtr]::Zero
  while ($window -eq [IntPtr]::Zero -and -not $app.HasExited) { $window = [Closing]::FindWindowW([IntPtr]::Zero, $title); Start-Sleep -Milliseconds 20 }
  # its first browser process, stopped before it can answer
  $frozen = $null
  $limit = [Diagnostics.Stopwatch]::StartNew()
  while (-not $frozen -and $limit.ElapsedMilliseconds -lt 5000) { $frozen = Get-Process msedgewebview2 -ErrorAction SilentlyContinue | Select-Object -First 1 }
  if ($frozen) { [Closing]::NtSuspendProcess($frozen.Handle) | Out-Null }
  Write-Host "CLOSE froze WebView2: $([bool]$frozen) after $($limit.ElapsedMilliseconds) ms"
  Start-Sleep -Milliseconds $delay
  [Closing]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
  $watch = [Diagnostics.Stopwatch]::StartNew()
  if ($app.WaitForExit(5000)) {
    Write-Host "CLOSE after $delay ms: exit $($app.ExitCode) in $($watch.ElapsedMilliseconds) ms $(Get-Content "$env:RUNNER_TEMP\closing.err" -TotalCount 2)"
    if ($app.ExitCode -ne 0) { $hung++ }
    Get-Process msedgewebview2 -ErrorAction SilentlyContinue | Stop-Process -Force
    continue
  }
  $hung++
  Write-Host "CLOSE after $delay ms: STILL RUNNING"
  if ($cdb -and -not $dumped) {
    $dumped = $true
    & $cdb.FullName -p $app.Id -c '~0kn 40; qd' 2>&1 | Select-Object -Last 48 | ForEach-Object { Write-Host "STACK $_" }
  }
  taskkill /T /F /PID $app.Id | Out-Null
  Get-Process msedgewebview2 -ErrorAction SilentlyContinue | Stop-Process -Force
}
Start-Sleep -Seconds 2
Write-Host "CLOSE hung or failed: $hung, WebView2 processes left: $(@(Get-Process msedgewebview2 -ErrorAction SilentlyContinue).Count), debugger: $([bool]$cdb)"
if ($hung) { exit 1 }
