# closes a WebView app at several points of its start and counts the processes that never leave
param([Parameter(Mandatory)][string]$HostDirectory, [Parameter(Mandatory)][string]$Bundle)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Closing {
  [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)] public static extern IntPtr FindWindowW(IntPtr cls, string title);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
}
'@
$cdb = Get-Item 'C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe' -ErrorAction SilentlyContinue
$dumped = $false
$hung = 0
foreach ($delay in 0, 0, 0, 100, 100, 300, 300, 700, 700, 1500, 1500, 4000, 4000) {
  $title = "Closing $([Guid]::NewGuid().ToString('N'))"
  $app = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru -ArgumentList "`"$title`"", '--software', '--app', "`"$Bundle`"" -RedirectStandardOutput "$env:RUNNER_TEMP\closing.log" -RedirectStandardError "$env:RUNNER_TEMP\closing.err"
  $null = $app.Handle
  $window = [IntPtr]::Zero
  while ($window -eq [IntPtr]::Zero -and -not $app.HasExited) { $window = [Closing]::FindWindowW([IntPtr]::Zero, $title); Start-Sleep -Milliseconds 20 }
  Start-Sleep -Milliseconds $delay
  [Closing]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
  $watch = [Diagnostics.Stopwatch]::StartNew()
  if ($app.WaitForExit(5000)) {
    Write-Host "CLOSE after $delay ms: exit $($app.ExitCode) in $($watch.ElapsedMilliseconds) ms $(Get-Content "$env:RUNNER_TEMP\closing.err" -TotalCount 2)"
    if ($app.ExitCode -ne 0) { $hung++ }
    continue
  }
  $hung++
  Write-Host "CLOSE after $delay ms: STILL RUNNING"
  if ($cdb -and -not $dumped) {
    $dumped = $true
    & $cdb.FullName -p $app.Id -c '~0kn 40; qd' 2>&1 | Select-Object -Last 48 | ForEach-Object { Write-Host "STACK $_" }
  }
  taskkill /T /F /PID $app.Id | Out-Null
}
Start-Sleep -Seconds 2
Write-Host "CLOSE hung or failed: $hung, WebView2 processes left: $(@(Get-Process msedgewebview2 -ErrorAction SilentlyContinue).Count), debugger: $([bool]$cdb)"
if ($hung) { exit 1 }
