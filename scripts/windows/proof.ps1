param(
  [Parameter(Mandatory)][string]$HostDirectory,
  [Parameter(Mandatory)][string]$Output,
  [Parameter(Mandatory)][ValidateSet('starter', 'team-machine', 'winui', 'webview', 'installed', 'dev', 'race')][string]$App,
  [Parameter(Mandatory)][string]$Bundle
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Output | Out-Null
$failures = [Collections.Generic.List[string]]::new()

Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public static class Desktop {
  [DllImport("kernel32.dll")] public static extern bool GetExitCodeProcess(IntPtr process, out uint code);
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr value);
  [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
  public static extern IntPtr FindWindowW(IntPtr cls, string title);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int width, int height, uint flags);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] static extern void mouse_event(uint flags, uint x, uint y, uint data, UIntPtr extraInfo);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr wnd, uint flag);
  [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr wnd);
  delegate bool EnumWindowsCallback(IntPtr hwnd, IntPtr data);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumWindowsCallback callback, IntPtr data);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
  [DllImport("dwmapi.dll")] public static extern int DwmFlush();
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr hwnd, int attribute, out Rect rect, int size);

  public static Rect Bounds(IntPtr hwnd) {
    Rect rect;
    Marshal.ThrowExceptionForHR(DwmGetWindowAttribute(hwnd, 9, out rect, Marshal.SizeOf(typeof(Rect))));
    return rect;
  }

  public static List<IntPtr> VisibleWindows(uint pid) {
    var windows = new List<IntPtr>();
    EnumWindows((hwnd, data) => {
      uint owner;
      GetWindowThreadProcessId(hwnd, out owner);
      if (owner == pid && IsWindowVisible(hwnd)) windows.Add(hwnd);
      return true;
    }, IntPtr.Zero);
    return windows;
  }

  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr hwnd, System.Text.StringBuilder name, int size);
  public static int ConsoleWindows() {
    var count = 0;
    EnumWindows((hwnd, data) => {
      var name = new System.Text.StringBuilder(64);
      GetClassNameW(hwnd, name, name.Capacity);
      var type = name.ToString();
      if (IsWindowVisible(hwnd) && (type == "ConsoleWindowClass" || type == "CASCADIA_HOSTING_WINDOW_CLASS")) count++;
      return true;
    }, IntPtr.Zero);
    return count;
  }

  public static void Wheel(int x, int y, int notches) {
    if (!SetCursorPos(x, y)) throw new InvalidOperationException("Could not position the runner cursor");
    mouse_event(0x0001, 1, 0, 0, UIntPtr.Zero);
    mouse_event(0x0800, 0, 0, unchecked((uint)(notches * 120)), UIntPtr.Zero);
  }

  public static void Click(int x, int y) {
    if (!SetCursorPos(x, y)) throw new InvalidOperationException("Could not position the runner cursor");
    mouse_event(0x0002, 0, 0, 0, UIntPtr.Zero);
    mouse_event(0x0004, 0, 0, 0, UIntPtr.Zero);
  }
}
'@
[Desktop]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null

function Save-Window($Window, $Name) {
  [Desktop]::DwmFlush() | Out-Null
  $bounds = [Desktop]::Bounds($Window)
  $bitmap = New-Object Drawing.Bitmap ($bounds.Right - $bounds.Left), ($bounds.Bottom - $bounds.Top)
  $graphics = [Drawing.Graphics]::FromImage($bitmap)
  try {
    $graphics.CopyFromScreen($bounds.Left, $bounds.Top, 0, 0, $bitmap.Size)
    $bitmap.Save((Join-Path $Output "$Name.png"), [Drawing.Imaging.ImageFormat]::Png)
  } finally {
    $graphics.Dispose()
    $bitmap.Dispose()
  }
}

function Save-Screen($Name) {
  Add-Type -AssemblyName System.Windows.Forms
  $bounds = [Windows.Forms.Screen]::PrimaryScreen.Bounds
  $bitmap = New-Object Drawing.Bitmap $bounds.Width, $bounds.Height
  $graphics = [Drawing.Graphics]::FromImage($bitmap)
  try {
    $graphics.CopyFromScreen(0, 0, 0, 0, $bitmap.Size)
    $bitmap.Save((Join-Path $Output "$Name.png"), [Drawing.Imaging.ImageFormat]::Png)
  } finally {
    $graphics.Dispose()
    $bitmap.Dispose()
  }
}

function Find-Element($Window, $Name, $Type) {
  $root = [Windows.Automation.AutomationElement]::FromHandle($Window)
  $condition = New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::NameProperty, $Name)
  if ($Type) {
    $byType = New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::ControlTypeProperty, $Type)
    $condition = [Windows.Automation.AndCondition]::new([Windows.Automation.Condition[]]@($condition, $byType))
  }
  $root.FindFirst([Windows.Automation.TreeScope]::Descendants, $condition)
}

function Wait-For($Process, $Description, [scriptblock]$Read) {
  Write-Host "Checking for $Description"
  $deadline = [DateTime]::UtcNow.AddSeconds(30)
  do {
    if ($Process.HasExited) { throw "One exited $($Process.ExitCode) before $Description" }
    $result = & $Read
    if ($result) { return $result }
    Start-Sleep -Milliseconds 100
  } while ([DateTime]::UtcNow -lt $deadline)
  throw "Timed out waiting for $Description"
}

function Measure-App($Name, $Title, $Bundle, [scriptblock]$Exercise) {
  $stdout = Join-Path $Output "$Name-stdout.log"
  $stderr = Join-Path $Output "$Name-stderr.log"
  $bun = Join-Path $HostDirectory 'one-windows-host.exe'
  $process = Start-Process $bun -WorkingDirectory $HostDirectory -ArgumentList @("`"$Title`"", '--software', '--app', "`"$Bundle`"") -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
  $window = [IntPtr]::Zero
  try {
    $null = $process.Handle
    Wait-For $process 'a presented Graphite frame' {
      Select-String -Quiet -SimpleMatch 'One presented its first Graphite frame' -Path $stdout
    } | Out-Null
    $window = Wait-For $process "the $Title desktop window" {
      $handle = [Desktop]::FindWindowW([IntPtr]::Zero, $Title)
      if ($handle -ne [IntPtr]::Zero) {
        [uint32]$owner = 0
        [Desktop]::GetWindowThreadProcessId($handle, [ref]$owner) | Out-Null
        if ($owner -eq $process.Id) { return $handle }
      }
    }
    if (-not [Desktop]::SetWindowPos($window, [IntPtr]::Zero, 0, 0, 0, 0, 0x0005)) {
      throw 'Could not place the window on the runner desktop'
    }
    & $Exercise $process $window
    Write-Host "Closing the $Title window"
    if (-not [Desktop]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) -or
        -not $process.WaitForExit(10000) -or $process.ExitCode -ne 0) {
      throw 'One did not stop cleanly when its window closed'
    }
  } catch {
    $failures.Add("$Name failed. $($_.Exception.Message)")
    # a stalled app has been seen once here and never on demand, so keep every thread's stack
    if (-not $process.HasExited) {
      & 'C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe' -p $process.Id -c '~*kn 40; qd' 2>&1 | Set-Content (Join-Path $Output "$Name-stacks.log")
    }
    if ($window -ne [IntPtr]::Zero -and -not $process.HasExited) {
      try { Save-Window $window "$Name-failure" }
      catch { $failures.Add("$Name failure capture failed. $($_.Exception.Message)") }
    }
  } finally {
    if (-not $process.HasExited) { Stop-Process -Id $process.Id }
    Get-Content $stdout
    Get-Content $stderr
  }
}

function Measure-Control($Name, [scriptblock]$Exercise) {
  try { & $Exercise }
  catch {
    $failures.Add("WinUI $Name failed. $($_.Exception.Message)")
    Save-Screen "$App-$($Name -replace ' ', '-')-failure"
  }
}

function Assert-ControlBounds($Element, $MinimumHeight) {
  $bounds = $Element.Current.BoundingRectangle
  if ($Element.Current.IsOffscreen -or $bounds.IsEmpty -or $bounds.Height -lt $MinimumHeight) {
    throw "The native control is clipped ($bounds)"
  }
}

if ($App -eq 'dev') {
  $route = Join-Path $HostDirectory 'routes/index.windows.tsx'
  $original = [IO.File]::ReadAllText($route)
  $stdout = Join-Path $Output 'dev-stdout.log'
  $stderr = Join-Path $Output 'dev-stderr.log'
  $window = [IntPtr]::Zero
  $server = $null
  $process = $null
  function Edit-Page([string] $Label) {
    [IO.File]::WriteAllText($route, $original.Replace('Installed One app', $Label))
  }
  try {
    [IO.File]::WriteAllText($route, 'export default function BadStartup( {')
    $server = Start-Process $Bundle -ArgumentList @('dev', '--target', 'windows', '--root', "`"$HostDirectory`"", '--port', '0') -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
    $process = Wait-For $server 'the native Windows development host' {
      $candidate = Get-CimInstance Win32_Process -Filter "ParentProcessId=$($server.Id) AND Name='one-windows-host.exe'"
      if ($candidate) { Get-Process -Id $candidate.ProcessId }
    }
    Wait-For $process 'a reported first compile error' {
      Select-String -Quiet -SimpleMatch '/native.bundle failed' -Path $stderr
    } | Out-Null
    $window = Wait-For $process 'the native development window' {
      $visible = [Desktop]::VisibleWindows($process.Id)
      foreach ($handle in $visible) {
        $rect = [Desktop]::Bounds($handle)
        if (($rect.Right - $rect.Left) -gt 500) { return $handle }
      }
    }
    if (-not [Desktop]::SetWindowPos($window, [IntPtr]::Zero, 0, 0, 0, 0, 0x0005)) { throw 'Could not position the development window' }
    Edit-Page 'After initial error'
    Wait-For $process 'the corrected initial route' { Find-Element $window 'After initial error' } | Out-Null
    Edit-Page 'Live edit'
    Wait-For $process 'an edit in the same window' { Find-Element $window 'Live edit' } | Out-Null
    Save-Window $window 'dev-edit'
    $offset = (Get-Item $stderr).Length
    [IO.File]::WriteAllText($route, 'export default function BadUpdate( {')
    Wait-For $process 'a reported edit error' { (Get-Item $stderr).Length -gt $offset } | Out-Null
    Edit-Page 'After edit error'
    Wait-For $process 'recovery after a bad edit' { Find-Element $window 'After edit error' } | Out-Null
    [IO.File]::WriteAllText($route, "throw new Error('throw in dev route')`n" + $original)
    Wait-For $process 'the route error' { Select-String -Quiet -SimpleMatch 'throw in dev route' -Path $stderr } | Out-Null
    Edit-Page 'After module error'
    Wait-For $process 'recovery after a throwing route' { Find-Element $window 'After module error' } | Out-Null
    Save-Window $window 'dev-recovered'
    # keep the child's handle while it exits, since Get-Process only looked up its id
    $hostHandle = $process.Handle
    Stop-Process -Id $server.Id
    if (-not $process.WaitForExit(10000)) { throw 'The Windows host outlived one dev' }
    [uint32]$code = 0
    if (-not [Desktop]::GetExitCodeProcess($hostHandle, [ref]$code)) { throw 'Could not read the Windows host exit code' }
    if ($code -ne 0) { throw "App exited with code $code" }
    Write-Host 'Windows dev opened, refreshed, recovered and closed in the same process.'
  } finally {
    if ($server -and -not $server.HasExited) { Stop-Process -Id $server.Id }
    if ($process -and -not $process.HasExited) {
      if ($window -ne [IntPtr]::Zero) { Save-Window $window 'dev-failure' }
      Stop-Process -Id $process.Id
    }
    [IO.File]::WriteAllText($route, $original)
    if (Test-Path $stdout) { Get-Content $stdout -Tail 12 }
    if (Test-Path $stderr) { Get-Content $stderr -Tail 20 }
  }
}

if ($App -eq 'installed') {
  Add-Type -AssemblyName System.Windows.Forms
  Measure-Control 'double-click' {
    # what Explorer does with a double-click: the shell opens the executable with no arguments
    # the runner's own agent already has a console open
    $consoles = [Desktop]::ConsoleWindows()
    $opened = Start-Process (Join-Path $HostDirectory 'one-windows-host.exe') -PassThru
    try {
      $null = $opened.Handle
      $window = Wait-For $opened 'the double-clicked app window' {
        $handle = [Desktop]::FindWindowW([IntPtr]::Zero, 'Installed App')
        if ($handle -ne [IntPtr]::Zero) { return $handle }
      }
      Wait-For $opened 'the double-clicked app page' { Find-Element $window 'Installed One app' } | Out-Null
      Start-Sleep -Seconds 1
      $added = [Desktop]::ConsoleWindows() - $consoles
      Write-Host "Console windows before $consoles, opened $added"
      if ($added -ne 0) { throw 'the app opened a console window' }
    } finally {
      Save-Screen 'installed-screen'
      if (-not $opened.HasExited) { $opened.CloseMainWindow() | Out-Null; if (-not $opened.WaitForExit(10000)) { $opened.Kill() } }
    }
  }
  Measure-App 'installed' 'One app' $Bundle {
    param($process, $window)
    Wait-For $process 'the page' { Find-Element $window 'Installed One app' } | Out-Null
    Save-Window $window 'installed'

    Measure-Control 'control styles' {
      # One's own stylesheet indents a list by 1.15em, 18 pixels here; without it the default is 40
      $before = Wait-For $process 'the Markdown paragraph' { Find-Element $window 'Before the list' }
      $item = Wait-For $process 'the Markdown list item' { Find-Element $window 'Indented item' }
      $indent = $item.Current.BoundingRectangle.X - $before.Current.BoundingRectangle.X
      Write-Host "Markdown list indent $indent"
      if ($indent -lt 10 -or $indent -gt 30) { throw "a Markdown list is indented by $indent pixels, not 18" }
    }

    Measure-Control 'typing' {
      $field = Wait-For $process 'the text field' { Find-Element $window 'Message' ([Windows.Automation.ControlType]::Edit) }
      $bounds = $field.Current.BoundingRectangle
      [Desktop]::Click(($bounds.X + $bounds.Width / 2), ($bounds.Y + $bounds.Height / 2))
      Wait-For $process 'focus in the text field' { $field.Current.HasKeyboardFocus } | Out-Null
      [Windows.Forms.SendKeys]::SendWait('Hello from Windows')
      Wait-For $process 'typed text in the page' { Find-Element $window 'Entered Hello from Windows' } | Out-Null
      [Windows.Forms.SendKeys]::SendWait('{BACKSPACE 8}')
      Wait-For $process 'deleted text in the page' { Find-Element $window 'Entered Hello from' } | Out-Null
      # typed as fast as the runner sends keys: a field must keep every character
      [Windows.Forms.SendKeys]::SendWait('{BACKSPACE 10}')
      Wait-For $process 'an empty field in the page' { (Find-Element $window 'Entered') -or (Find-Element $window 'Entered ') } | Out-Null
      $line = 'Pack my box with five dozen liquor jugs, then type it all again without losing a letter'
      [Windows.Forms.SendKeys]::SendWait($line)
      Wait-For $process 'the whole typed line in the page' { Find-Element $window "Entered $line" } | Out-Null
      $shown = $field.GetCurrentPattern([Windows.Automation.ValuePattern]::Pattern).Current.Value
      if ($shown -cne $line) { throw "The field holds '$shown'" }
      if (-not (Find-Element $window 'Focused 1')) { throw 'one click focused the field more than once' }
      Start-Sleep -Milliseconds 700
      Save-Window $window 'installed-typed'
    }

    Measure-Control 'typing lines' {
      $area = Wait-For $process 'the multi-line field' { Find-Element $window 'Notes' ([Windows.Automation.ControlType]::Edit) }
      $bounds = $area.Current.BoundingRectangle
      [Desktop]::Click(($bounds.X + $bounds.Width / 2), ($bounds.Y + $bounds.Height / 2))
      Wait-For $process 'focus in the multi-line field' { $area.Current.HasKeyboardFocus } | Out-Null
      # enter, then an edit in the middle: the cursor must stay where the person put it
      foreach ($keys in 'one', '~', 'two', '~', 'three', '{UP}', '{END}', ' and more') {
        [Windows.Forms.SendKeys]::SendWait($keys)
        Start-Sleep -Milliseconds 200
      }
      Start-Sleep -Milliseconds 700
      Save-Window $window 'installed-lines'
      $expected = 'Notes "one\ntwo and more\nthree"'
      if (-not (Find-Element $window $expected)) {
        $all = [Windows.Automation.AutomationElement]::FromHandle($window).FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition)
        throw "the app holds $(@($all | ForEach-Object { $_.Current.Name } | Where-Object { $_ -like 'Notes "*' }) -join ' ')"
      }
    }

    Measure-Control 'scrolling' {
      $row = Wait-For $process 'the first row' { Find-Element $window 'Row 1' }
      $bounds = $row.Current.BoundingRectangle
      $x = $bounds.X + 40; $y = $bounds.Y + $bounds.Height / 2
      1..5 | ForEach-Object { [Desktop]::Wheel($x, $y, -1); Start-Sleep -Milliseconds 60 }
      Wait-For $process 'the page to report scrolling' { -not (Find-Element $window 'Scrolled 0') } | Out-Null
      Start-Sleep -Milliseconds 700
      Save-Window $window 'installed-scrolled'
      1..12 | ForEach-Object { [Desktop]::Wheel($x, $y, 1); Start-Sleep -Milliseconds 60 }
      Wait-For $process 'the list back at its top' { Find-Element $window 'Scrolled 0' } | Out-Null
    }

    Measure-Control 'resizing' {
      if (-not [Desktop]::SetWindowPos($window, [IntPtr]::Zero, 0, 0, 640, 600, 0x0006)) { throw 'Could not resize the window' }
      $narrow = Wait-For $process 'the narrow width in the page' {
        foreach ($width in 560..640) { $found = Find-Element $window "Window $width wide"; if ($found) { return $found } }
      }
      Write-Host $narrow.Current.Name
      Start-Sleep -Milliseconds 700
      Save-Window $window 'installed-resized'
    }
  }

  function Press-Control($Name) {
    $control = Wait-For $process "the visible $Name control" {
      $element = Find-Element $window $Name
      if (-not $element) { return }
      $current = $element.Current
      if ($current.IsEnabled -and -not $current.IsOffscreen -and -not $current.BoundingRectangle.IsEmpty) {
        return $element
      }
    }
    [Desktop]::DwmFlush() | Out-Null
    Assert-ControlBounds $control 14
    $bounds = $control.Current.BoundingRectangle
    Write-Host "Clicking $Name in $bounds"
    [Desktop]::Click(($bounds.X + $bounds.Width / 2), ($bounds.Y + $bounds.Height / 2))
  }

  function Choose-Note {
    Press-Control 'Choose note'
    Wait-For $process 'a foreground file picker owned by the app' {
      $front = [Desktop]::GetForegroundWindow()
      if ($front -ne [IntPtr]::Zero -and $front -ne $window -and
          [Desktop]::GetAncestor($front, 3) -eq $window -and -not [Desktop]::IsWindowEnabled($window)) {
        $editor = [Windows.Automation.AutomationElement]::FromHandle($front).FindFirst(
          [Windows.Automation.TreeScope]::Descendants,
          [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::ControlTypeProperty, [Windows.Automation.ControlType]::Edit))
        if ($editor) { return $front }
      }
    } | Out-Null
  }

  function Note-Action($Target, $Expected) {
    Press-Control 'Note actions'
    $first = Wait-For $process 'both entries in the native actions menu' {
      foreach ($owner in [Desktop]::VisibleWindows($process.Id)) {
        $item = Find-Element $owner 'Save a copy' ([Windows.Automation.ControlType]::MenuItem)
        $next = Find-Element $owner 'Reopen copy' ([Windows.Automation.ControlType]::MenuItem)
        if ($item -and $next -and -not $item.Current.IsOffscreen -and -not $next.Current.IsOffscreen) { return $item }
      }
    }
    Wait-For $process 'focus on Save a copy' { $first.Current.HasKeyboardFocus } | Out-Null
    if ($Target -eq 'Reopen copy') {
      [Windows.Forms.SendKeys]::SendWait('{DOWN}')
      Wait-For $process 'keyboard selection of Reopen copy' {
        [Windows.Automation.AutomationElement]::FocusedElement.Current.Name -eq 'Reopen copy'
      } | Out-Null
    }
    [Windows.Forms.SendKeys]::SendWait('{ENTER}')
    Wait-For $process $Expected { Find-Element $window $Expected } | Out-Null
  }

  Measure-App 'choose' 'One app' $Bundle {
    param($process, $window)
    Press-Control 'Open notes'
    Measure-Control 'SDK clipboard' {
      Set-Clipboard -Value 'Text from the Windows clipboard'
      Press-Control 'Read clipboard'
      Wait-For $process 'clipboard contents in Markdown' { Find-Element $window 'Text from the Windows clipboard' } | Out-Null
      Save-Window $window 'installed-clipboard'
    }
    Choose-Note
    Save-Screen 'installed-dialog'
    [Windows.Forms.SendKeys]::SendWait('{ESC}')
    Wait-For $process 'cancellation and restored owner' {
      [Desktop]::IsWindowEnabled($window) -and (Find-Element $window 'Canceled')
    } | Out-Null
    $path = Join-Path $env:RUNNER_TEMP 'morning.md'
    [IO.File]::WriteAllText($path, 'Morning note')
    Choose-Note
    Set-Clipboard -Value $path
    [Windows.Forms.SendKeys]::SendWait('%n^a^v{ENTER}')
    Wait-For $process 'the chosen file name' { Find-Element $window 'Opened morning.md' } | Out-Null
    Wait-For $process 'the chosen path' { Find-Element $window $path } | Out-Null
    Wait-For $process 'the note in Markdown' { Find-Element $window 'Morning note' } | Out-Null
    Press-Control 'Memo'
    Wait-For $process 'focus in the note' { (Find-Element $window 'Memo' ([Windows.Automation.ControlType]::Edit)).Current.HasKeyboardFocus } | Out-Null
    [Windows.Forms.SendKeys]::SendWait('^{END} edited')
    Wait-For $process 'the edit' { Find-Element $window 'Morning note edited' } | Out-Null
    Note-Action 'Save a copy' 'Saved copy'
    Save-Window $window 'installed-note'
  }

  Measure-App 'reopen' 'One app' $Bundle {
    param($process, $window)
    Press-Control 'Open notes'
    Note-Action 'Reopen copy' 'Reopened copy'
    Wait-For $process 'the saved note on relaunch' { Find-Element $window 'Morning note edited' } | Out-Null
    Save-Window $window 'installed-reopened'
    Choose-Note
    # close the app while the WinRT picker is still open
  }
}

if ($App -eq 'race') {
  Add-Type -AssemblyName System.Windows.Forms
  function Tight($Name) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while ($clock.ElapsedMilliseconds -lt 5000) {
      $element = Find-Element $window $Name
      if ($element -and -not $element.Current.IsOffscreen -and -not $element.Current.BoundingRectangle.IsEmpty) { return $element }
    }
    throw "no $Name"
  }
  function Tap($Element) {
    $b = $Element.Current.BoundingRectangle
    [Desktop]::Click(($b.X + $b.Width / 2), ($b.Y + $b.Height / 2))
  }
  function Texts($Pattern) {
    $all = [Windows.Automation.AutomationElement]::FromHandle($window).FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition)
    @($all | ForEach-Object { $_.Current.Name } | Where-Object { $_ -match $Pattern } | Select-Object -Unique) -join ','
  }
  function Focused { try { $f = [Windows.Automation.AutomationElement]::FocusedElement; "$($f.Current.Name)/$($f.Current.ControlType.ProgrammaticName)" } catch { 'error' } }
  foreach ($n in 1..10) {
    Measure-App "race$n" 'One app' $Bundle {
      param($process, $window)
      Tight 'Race page' | Out-Null
      Start-Sleep -Milliseconds 400
      Write-Host "RESULT $n open focus=$(Focused) $(Texts '^Focused')"
      if ($n -eq 1) { Save-Window $window 'first' }
      if ($n -eq 1) {
        $all = [Windows.Automation.AutomationElement]::FromHandle($window).FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition)
        $all | ForEach-Object { $c = $_.Current; Write-Host "RESULT tree $($c.ControlType.ProgrammaticName) '$($c.Name)' $($c.BoundingRectangle) $($c.IsKeyboardFocusable)" }
      }
      if ($n -eq 4) {
        Tap (Tight 'Gone')
        Start-Sleep -Milliseconds 400
        Write-Host "RESULT $n removed focus=$(Focused) $(Texts '^(Focused|Blurs|Gone)')"
        [Windows.Forms.SendKeys]::SendWait('g')
        Start-Sleep -Milliseconds 200
        Write-Host "RESULT $n removed key $(Texts '^(Entered|Keys)')"
      }
      if ($n -eq 5) {
        Tap (Tight 'Notes')
        Start-Sleep -Milliseconds 300
        [Windows.Forms.SendKeys]::SendWait('{TAB}')
        Start-Sleep -Milliseconds 300
        Write-Host "RESULT $n tab to button focus=$(Focused)"
        Save-Window $window 'button-focus'
        [Windows.Forms.SendKeys]::SendWait('+{TAB}')
        Start-Sleep -Milliseconds 300
        Write-Host "RESULT $n shift tab focus=$(Focused)"
        [Windows.Forms.SendKeys]::SendWait('{TAB}')
        Start-Sleep -Milliseconds 300
        [Windows.Forms.SendKeys]::SendWait(' ')
        Tight 'Second page' | Out-Null
        Start-Sleep -Milliseconds 300
        Write-Host "RESULT $n space pressed the button focus=$(Focused)"
        [Windows.Forms.SendKeys]::SendWait('{TAB}{TAB}')
        Start-Sleep -Milliseconds 300
        Write-Host "RESULT $n second page tabs focus=$(Focused)"
        [Windows.Forms.SendKeys]::SendWait('{ENTER}')
        Tight 'Race page' | Out-Null
        Start-Sleep -Milliseconds 300
      }
      if ($n -eq 3) {
        [Windows.Forms.SendKeys]::SendWait('k{TAB}')
        Start-Sleep -Milliseconds 300
        Write-Host "RESULT $n first tab focus=$(Focused) $(Texts '^(Focused|Blurs|Entered|Keys)')"
      }
      Tap (Tight 'Message')
      Start-Sleep -Milliseconds 400
      Write-Host "RESULT $n clicked focus=$(Focused) $(Texts '^Focused')"
      if ($n -le 2) {
        [Windows.Forms.SendKeys]::SendWait('hi')
        foreach ($k in 1..7) {
          [Windows.Forms.SendKeys]::SendWait('{TAB}')
          Start-Sleep -Milliseconds 250
          Write-Host "RESULT $n tab $k focus=$(Focused) $(Texts '^(Focused|Tabs|Entered|Blurs|Keys)')"
        }
        Save-Window $window "tabbed$n"
        Tap (Tight 'Message')
        Start-Sleep -Milliseconds 300
        Tap (Tight 'Race page')
        Start-Sleep -Milliseconds 300
        [Windows.Forms.SendKeys]::SendWait('zq')
        Start-Sleep -Milliseconds 300
        Write-Host "RESULT $n page click focus=$(Focused) $(Texts '^(Focused|Blurs|Entered|Keys)')"
        Tap (Tight 'Message')
        Start-Sleep -Milliseconds 300
        [Windows.Forms.SendKeys]::SendWait('yo{BACKSPACE}{ENTER}')
        Start-Sleep -Milliseconds 300
        Write-Host "RESULT $n typed again focus=$(Focused) $(Texts '^(Focused|Blurs|Entered|Keys)')"
      }
      foreach ($k in 1..5) {
        Tap (Tight 'Open')
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $read = Tight 'Read'
        Tap $read
        $at = $clock.ElapsedMilliseconds
        Start-Sleep -Milliseconds 500
        Write-Host "RESULT $n race $k after ${at}ms $(Texts '^Pressed')"
        if ($n -eq 1 -and $k -eq 1) { Save-Window $window 'second' }
        Tap (Tight 'Back')
        Tight 'Race page' | Out-Null
        Start-Sleep -Milliseconds 300
      }
    }
  }
}

if ($App -eq 'webview') {
  Measure-App 'webview' 'One WebView' $Bundle {
    param($process, $window)
    Add-Type -AssemblyName System.Drawing
    # the yellow bar is One's own, the cyan box is a WebView and the blue one a DOM component
    Wait-For $process 'the page and its WebViews' {
      Save-Window $window 'webview'
      $image = [Drawing.Bitmap]::FromFile((Join-Path $Output 'webview.png'))
      try {
        $colors = foreach ($y in 40..($image.Height - 8)) { $image.GetPixel(650, $y).ToArgb(); $image.GetPixel(160, $y).ToArgb() }
        -not (@(-256, -16711681, -16776961) | Where-Object { $colors -notcontains $_ })
      } finally { $image.Dispose() }
    } | Out-Null
  }
}

if ($App -eq 'starter') {
  Measure-App 'starter' 'One Starter' $Bundle {
    param($process, $window)
    $button = Wait-For $process 'the starter counter in UI Automation' { Find-Element $window 'Count 0' }
    Save-Window $window 'starter'
    $button.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
    Wait-For $process 'the incremented counter in UI Automation' { Find-Element $window 'Count 1' } | Out-Null
    Start-Sleep -Milliseconds 700
    Save-Window $window 'starter-incremented'
  }
}

if ($App -eq 'team-machine') {
  $env:VITE_TM_FIXTURE_ONLY = '1'
  $env:ONE_PUBLIC_TM_DEMO = '1'
  Measure-App 'team-machine' 'Team Machine Fixture' $Bundle {
    param($process, $window)
    Wait-For $process 'the Team Machine fixture navigation' { Find-Element $window 'Feed' } | Out-Null
    Save-Window $window 'team-machine'
  }
}

if ($App -eq 'winui') {
  Measure-App 'winui' 'One WinUI Controls' $Bundle {
    param($process, $window)

    Measure-Control 'button' {
      $button = Wait-For $process 'the WinUI button' { Find-Element $window 'Increment' }
      Assert-ControlBounds $button 20
      $button.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
      Wait-For $process 'the WinUI click in the DOM' { Find-Element $window 'Count 1' } | Out-Null
    }

    Measure-Control 'fixed size button' {
      $button = Wait-For $process 'the fixed size WinUI button' { Find-Element $window 'Fixed size increment' }
      $button.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
      Wait-For $process 'the fixed size WinUI click in the DOM' { Find-Element $window 'Fixed button pressed' } | Out-Null
      Assert-ControlBounds $button 32
    }

    Measure-Control 'toggle' {
      $toggle = Wait-For $process 'the WinUI toggle' { Find-Element $window 'Live updates' }
      $toggle.GetCurrentPattern([Windows.Automation.TogglePattern]::Pattern).Toggle()
      Wait-For $process 'the WinUI toggle in the DOM' { Find-Element $window 'Updates enabled' } | Out-Null
      Assert-ControlBounds $toggle 20
    }

    Measure-Control 'text input' {
      $editor = Wait-For $process 'the WinUI text field' { Find-Element $window 'Message' ([Windows.Automation.ControlType]::Edit) }
      $text = [string][char]0x3042 + [char]0x5b57
      $value = $editor.GetCurrentPattern([Windows.Automation.ValuePattern]::Pattern)
      $value.SetValue($text)
      if ($value.Current.Value -cne $text) { throw 'WinUI did not store the Unicode value' }
      Wait-For $process 'the WinUI text edit in the DOM' { Find-Element $window "Entered ${text}" } | Out-Null
      Assert-ControlBounds $editor 32
    }

    Measure-Control 'scroll' {
      $scroll = Wait-For $process 'the WinUI scroll view' { Find-Element $window 'Entries' }
      $scroll.GetCurrentPattern([Windows.Automation.ScrollPattern]::Pattern).SetScrollPercent(-1, 100)
      Wait-For $process 'the WinUI scroll in the DOM' { Find-Element $window 'Entries scrolled' } | Out-Null
      Assert-ControlBounds $scroll 92
    }

    Measure-Control 'menu' {
      $menu = Wait-For $process 'the WinUI menu' { Find-Element $window 'Sort order' }
      Assert-ControlBounds $menu 20
      $bounds = $menu.Current.BoundingRectangle
      [Desktop]::Click(($bounds.X + $bounds.Width / 2), ($bounds.Y + $bounds.Height / 2))
      $item = Wait-For $process 'the open WinUI menu item' {
        foreach ($owner in [Desktop]::VisibleWindows($process.Id)) {
          $candidate = Find-Element $owner 'Oldest' ([Windows.Automation.ControlType]::MenuItem)
          if ($candidate -and -not $candidate.Current.IsOffscreen) { return $candidate }
        }
      }
      Save-Window $window 'winui-menu'
      $item.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
      Wait-For $process 'the WinUI menu selection in the DOM' { Find-Element $window 'Order Oldest' } | Out-Null
    }

    Save-Window $window 'winui'
  }
}

if ($failures.Count -gt 0) { throw ($failures -join [Environment]::NewLine) }
