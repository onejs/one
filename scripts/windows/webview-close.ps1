# opens and closes a WebView app again and again. a run that never paints or never leaves
# prints the stack of every thread
param([Parameter(Mandatory)][string]$HostDirectory, [Parameter(Mandatory)][string]$Bundle)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Closing {
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr value);
  [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)] public static extern IntPtr FindWindowW(IntPtr cls, string title);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int width, int height, uint flags);
}
'@
[Closing]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$cdb = 'C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe'
function Show-Stacks($App, $Why) {
  $script:failed++
  Write-Host "CLOSE $Why"
  if ($script:failed -eq 1) {
    & $cdb -p $App.Id -c '~*kn 40; qd' 2>&1 | Select-Object -First 500 | ForEach-Object { Write-Host "STACK $_" }
  }
}
# the yellow bar is One's own, the cyan box is the WebView's
function Read-Page {
  $bitmap = New-Object Drawing.Bitmap 700, 560
  $graphics = [Drawing.Graphics]::FromImage($bitmap)
  $graphics.CopyFromScreen(0, 0, 0, 0, $bitmap.Size)
  $yellow = $cyan = $false
  for ($y = 60; $y -lt 560; $y += 4) {
    if ($bitmap.GetPixel(650, $y).ToArgb() -eq -256) { $yellow = $true }
    if ($bitmap.GetPixel(160, $y).ToArgb() -eq -16711681) { $cyan = $true }
  }
  $graphics.Dispose(); $bitmap.Dispose()
  $yellow, $cyan
}
$failed = 0
foreach ($turn in 1..10) {
  $title = "Closing $([Guid]::NewGuid().ToString('N'))"
  $app = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru -ArgumentList "`"$title`"", '--software', '--app', "`"$Bundle`"" -RedirectStandardOutput "$env:RUNNER_TEMP\closing.log" -RedirectStandardError "$env:RUNNER_TEMP\closing.err"
  $null = $app.Handle
  $watch = [Diagnostics.Stopwatch]::StartNew()
  $window = [IntPtr]::Zero
  while ($window -eq [IntPtr]::Zero -and -not $app.HasExited) { $window = [Closing]::FindWindowW([IntPtr]::Zero, $title); Start-Sleep -Milliseconds 20 }
  $yellow = $cyan = $false
  $painted = $null
  while (-not ($yellow -and $cyan) -and $watch.Elapsed.TotalSeconds -lt 15 -and -not $app.HasExited) {
    [Closing]::SetWindowPos($window, [IntPtr](-1), 0, 0, 0, 0, 0x0041) | Out-Null
    $yellow, $cyan = Read-Page
    if ($yellow -and -not $painted) { $painted = $watch.ElapsedMilliseconds }
    Start-Sleep -Milliseconds 100
  }
  Write-Host "CLOSE turn ${turn}: One painted at $painted ms, everything by $($watch.ElapsedMilliseconds) ms"
  if (-not ($yellow -and $cyan)) { Show-Stacks $app "turn ${turn}: page incomplete, One $yellow, WebView $cyan" }
  [Closing]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
  $watch.Restart()
  if ($app.WaitForExit(10000)) { Write-Host "CLOSE turn ${turn}: exit $($app.ExitCode) in $($watch.ElapsedMilliseconds) ms $(Get-Content "$env:RUNNER_TEMP\closing.err" -TotalCount 2)" }
  else {
    Show-Stacks $app "turn ${turn}: still running after its window closed"
    taskkill /T /F /PID $app.Id | Out-Null
  }
}
Write-Host "CLOSE failed: $failed"
if ($failed) { exit 1 }
