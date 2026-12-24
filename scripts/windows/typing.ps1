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
      $condition = [Windows.Automation.AndCondition]::new([Windows.Automation.Condition[]]@(
        [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::NameProperty, $Name),
        [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::ControlTypeProperty, [Windows.Automation.ControlType]::Edit)))
      $field = [Windows.Automation.AutomationElement]::FromHandle($window).FindFirst([Windows.Automation.TreeScope]::Descendants, $condition)
      if ($field) { return $field }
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

$form = @'
Add-Type -AssemblyName System.Windows.Forms
$form = New-Object Windows.Forms.Form -Property @{ Text = 'Plain Window'; Width = 900; Height = 200; StartPosition = 'Manual'; Location = '40,40' }
$box = New-Object Windows.Forms.TextBox -Property @{ AccessibleName = 'Plain'; Width = 800; Left = 20; Top = 40 }
$form.Controls.Add($box); $form.Add_Shown({ $form.Activate() }); [Windows.Forms.Application]::Run($form)
'@
$plain = Start-Process powershell -PassThru -ArgumentList '-STA', '-NoProfile', '-EncodedCommand', ([Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($form)))
try { Test-Typing 'Plain Window' 'Plain' } finally { Stop-Process -Id $plain.Id -Force }
$app = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru -ArgumentList '"Typing App"', '--software', '--app', "`"$Bundle`"" -RedirectStandardError (Join-Path $Output 'stderr.log') -RedirectStandardOutput (Join-Path $Output 'stdout.log')
try { Test-Typing 'Typing App' 'Controlled'; Test-Typing 'Typing App' 'Uncontrolled' } finally { Stop-Process -Id $app.Id -Force; Get-Content (Join-Path $Output 'stderr.log') }
