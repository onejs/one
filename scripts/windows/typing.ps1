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
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out Rect r);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, System.Text.StringBuilder l);
  delegate bool Each(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, Each e, IntPtr l);
  public static IntPtr Child(IntPtr parent) { var found = IntPtr.Zero; EnumChildWindows(parent, (h, l) => { found = h; return false; }, IntPtr.Zero); return found; }
  public static Rect Bounds(IntPtr h) { Rect r; GetWindowRect(h, out r); return r; }
  public static string Text(IntPtr h) { var t = new System.Text.StringBuilder(512); SendMessageW(h, 0x000D, (IntPtr)512, t); return t.ToString(); }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern short VkKeyScanW(char c);
  [DllImport("user32.dll")] static extern uint MapVirtualKeyW(uint c, uint t);
  [DllImport("user32.dll")] static extern void keybd_event(byte v, byte s, uint f, UIntPtr e);
  public static void Hold(char c, int ms) { var v = (byte)VkKeyScanW(c); var s = (byte)MapVirtualKeyW(v, 0); keybd_event(v, s, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(ms); keybd_event(v, s, 2, UIntPtr.Zero); }
  public static void Click(int x, int y) { SetCursorPos(x, y); mouse_event(2,0,0,0,UIntPtr.Zero); mouse_event(4,0,0,0,UIntPtr.Zero); }
}
'@
[Mouse]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$line = 'pack my box with five dozen liquor jugs then type it all again'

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
  if ($Name -eq 'Plain') {
    $deadline = [DateTime]::UtcNow.AddSeconds(20)
    do { Start-Sleep -Milliseconds 200; $window = [Mouse]::FindWindowW([IntPtr]::Zero, $Title); $box = [Mouse]::Child($window) } while ($box -eq [IntPtr]::Zero -and [DateTime]::UtcNow -lt $deadline)
    if ($box -eq [IntPtr]::Zero) { throw "window $window has no text box" }
    $edges = [Mouse]::Bounds($box); $x = ($edges.Left + $edges.Right) / 2; $y = ($edges.Top + $edges.Bottom) / 2
    $read = { [Mouse]::Text($box) }
  } else {
    $field = Find-Field $Title $Name
    $bounds = $field.Current.BoundingRectangle; $x = $bounds.X + $bounds.Width / 2; $y = $bounds.Y + $bounds.Height / 2
    $read = { $field.GetCurrentPattern([Windows.Automation.ValuePattern]::Pattern).Current.Value }
  }
  foreach ($way in 'burst', 'every 80 ms', 'held 40 ms') {
    [Mouse]::Click($x, $y)
    Start-Sleep -Milliseconds 400
    $before = & $read
    $expected = $before + $line
    # end, then type: nothing here depends on an earlier key arriving
    foreach ($try in 1..3) { [Windows.Forms.SendKeys]::SendWait('{END}'); Start-Sleep -Milliseconds 40 }
    switch ($way) {
      'burst' { [Windows.Forms.SendKeys]::SendWait($line) }
      'every 80 ms' { foreach ($key in $line.ToCharArray()) { [Windows.Forms.SendKeys]::SendWait([string]$key); Start-Sleep -Milliseconds 80 } }
      'held 40 ms' { foreach ($key in $line.ToCharArray()) { [Mouse]::Hold($key, 40); Start-Sleep -Milliseconds 40 } }
    }
    Start-Sleep -Milliseconds 1000
    $shown = & $read
    $verdict = if ($shown -ceq $expected) { 'KEPT' } else { "LOST $($expected.Length - $shown.Length) of $($line.Length)" }
    Write-Host ("TYPING {0,-13} {1,-11} {2} | {3}" -f $Name, $way, $verdict, $shown.Substring([Math]::Min($before.Length, $shown.Length)))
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
foreach ($variant in 'as shipped', 'no window listener', 'field in the main layer') {
  $env:ONE_NO_ROOT_KEYS = if ($variant -eq 'no window listener') { '1' } else { '' }
  $env:ONE_TEXT_INLINE = if ($variant -eq 'field in the main layer') { '1' } else { '' }
  Write-Host "TYPING == $variant"
  $log = Join-Path $Output "$($variant -replace ' ', '-').log"
  $app = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru -ArgumentList '"Typing App"', '--software', '--app', "`"$Bundle`"" -RedirectStandardError $log -RedirectStandardOutput (Join-Path $Output 'stdout.log')
  foreach ($name in 'Uncontrolled', 'Controlled') { try { Test-Typing 'Typing App' $name } catch { $failed = $true; Write-Host "$name $_" } }
  if (-not $app.HasExited) { Stop-Process -Id $app.Id -Force; $app.WaitForExit() }
  Start-Sleep -Milliseconds 300
  Get-Content $log | Where-Object { $_ -like 'EV *' } | ForEach-Object { ($_ -split ' ')[2] } | Group-Object | ForEach-Object { Write-Host "TYPING steps $($_.Name): $($_.Count)" }
  Get-Content $log | Where-Object { $_ -notlike 'EV *' } | Select-Object -First 5
}
if ($failed) { throw 'a field could not be tested' }
