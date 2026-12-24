param([Parameter(Mandatory)][string]$HostDirectory, [Parameter(Mandatory)][string]$Bundle, [Parameter(Mandatory)][string]$Output)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Output | Out-Null
Add-Type -AssemblyName System.Windows.Forms, UIAutomationClient, UIAutomationTypes
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class Mouse {
  [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] static extern void mouse_event(uint f, uint x, uint y, uint d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(IntPtr c, string t);
  public static void Click(int x, int y) { SetCursorPos(x, y); mouse_event(2,0,0,0,UIntPtr.Zero); mouse_event(4,0,0,0,UIntPtr.Zero); }
}
'@
[Mouse]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$line = 'Pack my box with five dozen liquor jugs then type it all again'

function Find-Field($Title, $Name) {
  $deadline = [DateTime]::UtcNow.AddSeconds(20)
  do {
    $window = [Mouse]::FindWindowW([IntPtr]::Zero, $Title)
    if ($window -ne [IntPtr]::Zero) {
      $condition = New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::ControlTypeProperty, [Windows.Automation.ControlType]::Edit)
      foreach ($field in [Windows.Automation.AutomationElement]::FromHandle($window).FindAll([Windows.Automation.TreeScope]::Descendants, $condition)) {
        if ($Name -eq 'Plain' -or $field.Current.Name -eq $Name) { return $field }
      }
    }
    Start-Sleep -Milliseconds 100
  } while ([DateTime]::UtcNow -lt $deadline)
  throw "No $Name field in $Title"
}

function Test-Typing($Title, $Name) {
  $field = Find-Field $Title $Name
  $bounds = $field.Current.BoundingRectangle
  foreach ($pace in 0, 20, 80) {
    [Mouse]::Click($bounds.X + $bounds.Width / 2, $bounds.Y + $bounds.Height / 2)
    Start-Sleep -Milliseconds 400
    [Windows.Forms.SendKeys]::SendWait('^a')
    Start-Sleep -Milliseconds 100
    [Windows.Forms.SendKeys]::SendWait('{DEL}')
    Start-Sleep -Milliseconds 300
    if ($pace) { foreach ($key in $line.ToCharArray()) { [Windows.Forms.SendKeys]::SendWait([string]$key); Start-Sleep -Milliseconds $pace } }
    else { [Windows.Forms.SendKeys]::SendWait($line) }
    Start-Sleep -Milliseconds 1200
    $shown = $field.GetCurrentPattern([Windows.Automation.ValuePattern]::Pattern).Current.Value
    $verdict = if ($shown -ceq $line) { 'KEPT' } else { "LOST $($line.Length - $shown.Length)" }
    Write-Host ("TYPING {0,-14} {1,3} ms: {2} | {3}" -f $Name, $pace, $verdict, $shown)
  }
}

$failed = $false
# the control: a stock Windows text box in its own process
Add-Type -ReferencedAssemblies System.Windows.Forms, System.Drawing -OutputType WindowsApplication -OutputAssembly (Join-Path $Output 'plain.exe') -TypeDefinition @'
using System.Windows.Forms;
static class Program {
  [System.STAThread] static void Main() {
    var form = new Form { Text = "Plain Window", Width = 900, Height = 200 };
    form.Controls.Add(new TextBox { Width = 800, Left = 20, Top = 40 });
    Application.Run(form);
  }
}
'@
$plain = Start-Process (Join-Path $Output 'plain.exe') -PassThru
try { Test-Typing 'Plain Window' 'Plain' } catch { $failed = $true; Write-Host "Plain $_" }
if (-not $plain.HasExited) { Stop-Process -Id $plain.Id -Force }

$env:ONE_KEY_TRACE = '1'
foreach ($filter in '', '1') {
  $env:ONE_KEY_FILTER = $filter
  Write-Host "TYPING with ContentPreTranslateMessage: $([bool]$filter)"
  $log = Join-Path $Output "keys$filter.log"
  $app = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru -ArgumentList '"Typing App"', '--software', '--app', "`"$Bundle`"" -RedirectStandardError $log -RedirectStandardOutput (Join-Path $Output 'stdout.log')
  foreach ($name in 'Uncontrolled', 'Controlled') { try { Test-Typing 'Typing App' $name } catch { $failed = $true; Write-Host "$name $_" } }
  if (-not $app.HasExited) { Stop-Process -Id $app.Id -Force; $app.WaitForExit() }
  Start-Sleep -Milliseconds 300
  Get-Content $log | Where-Object { $_ -like 'KEY *' } | ForEach-Object { $part = $_ -split ' '; "$($part[1]) $($part[2]) $($part[4..9] -join ' ')" } | Group-Object | ForEach-Object { Write-Host "TYPING keys $($_.Name): $($_.Count)" }
  Get-Content $log | Where-Object { $_ -notlike 'KEY *' } | Select-Object -First 5
}
if ($failed) { throw 'a field could not be tested' }
