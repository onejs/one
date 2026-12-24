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
$app = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru -ArgumentList '"Typing App"', '--software', '--app', "`"$Bundle`"" -RedirectStandardError (Join-Path $Output 'stderr.log') -RedirectStandardOutput (Join-Path $Output 'stdout.log')
foreach ($name in 'Controlled', 'Uncontrolled') { try { Test-Typing 'Typing App' $name } catch { $failed = $true; Write-Host "$name $_" } }
Stop-Process -Id $app.Id -Force
Get-Content (Join-Path $Output 'stderr.log')

$script = Join-Path $Output 'plain.ps1'
@'
Add-Type -AssemblyName System.Windows.Forms
$form = New-Object Windows.Forms.Form
$form.Text = 'Plain Window'; $form.Width = 900; $form.Height = 200
$box = New-Object Windows.Forms.TextBox
$box.Width = 800; $box.Left = 20; $box.Top = 40
$form.Controls.Add($box)
[Windows.Forms.Application]::Run($form)
'@ | Set-Content $script
$plain = Start-Process powershell -PassThru -WindowStyle Minimized -ArgumentList '-STA', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$script`"" -RedirectStandardError (Join-Path $Output 'plain.log')
try { Test-Typing 'Plain Window' 'Plain' } catch { $failed = $true; Write-Host "Plain $_"; Get-Content (Join-Path $Output 'plain.log') }
Stop-Process -Id $plain.Id -Force
if ($failed) { throw 'a field could not be tested' }
