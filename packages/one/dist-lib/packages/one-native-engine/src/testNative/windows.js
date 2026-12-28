import{access as f,mkdtemp as y}from"node:fs/promises";import{tmpdir as g}from"node:os";import{dirname as T,join as I,resolve as h}from"node:path";import{removeRetrying as b}from"../../../one-bundler/src/hostFiles.js";import{nativeTestConnection as E}from"./connection.js";import{command as P,desktopLog as A,isTestNode as v,waitForWindow as N,whenSettled as D}from"./transport.js";var x=String.raw`
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Capture {
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr value);
  [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr hwnd, uint flags);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr hwnd, int attribute, out Rect bounds, int size);
  [DllImport("dwmapi.dll")] public static extern int DwmFlush();
  public static Rect Bounds(uint pid) {
    var window = GetAncestor(GetForegroundWindow(), 3);
    uint owner;
    GetWindowThreadProcessId(window, out owner);
    if (owner != pid) throw new InvalidOperationException("Bring the test app to the front to capture it");
    Rect bounds;
    Marshal.ThrowExceptionForHR(DwmGetWindowAttribute(window, 9, out bounds, Marshal.SizeOf(typeof(Rect))));
    return bounds;
  }
}
'@
[Capture]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
[Capture]::DwmFlush() | Out-Null
$bounds = [Capture]::Bounds($env:ONE_CAPTURE_PID)
$image = [Drawing.Bitmap]::new(($bounds.Right - $bounds.Left), ($bounds.Bottom - $bounds.Top))
$graphics = [Drawing.Graphics]::FromImage($image)
try {
  $graphics.CopyFromScreen([int]$bounds.Left, [int]$bounds.Top, 0, 0, $image.Size)
  $image.Save($env:ONE_CAPTURE_FILE, [Drawing.Imaging.ImageFormat]::Png)
} finally {
  $graphics.Dispose()
  $image.Dispose()
}
`;function _(e){if(process.platform!=="win32"||process.arch!=="x64")throw new Error("The Windows test target requires Windows x64");if(!e.app||e.fps||e.bundleId||e.device||e.scheme)throw new Error("The Windows test target accepts only --app <built executable>");let o=h(e.app);return async c=>{await f(o);let p=await y(I(g(),"one-test-windows-")),u=A(p),s=E("Windows"),r,d=!1;async function l(){if(!d){d=!0;try{if(await s.close(),r){let n=setTimeout(()=>r?.kill(),2500);try{if(await r.exited!==0)throw await u.failure("The Windows test app failed")}finally{clearTimeout(n)}}}finally{await b(p,{recursive:!0,force:!0})}}}try{r=Bun.spawn([o,"--software"],{cwd:T(o),env:{...process.env,LOCALAPPDATA:p,ONE_TEST_CONNECTION:s.url,ONE_TEST_PATH:c.path,ONE_TEST_APPEARANCE:c.appearance},...u.streams});let n=r.pid,{request:i}=s,w=async()=>{let t=await i("snapshot");if(!Array.isArray(t)||!t.every(v))throw new Error("Invalid Windows test snapshot");return t},m=async(t,a)=>{await i("input",{x:t.x+t.width/2,y:t.y+t.height/2,value:a})};return await Promise.race([s.ready(),r.exited.then(()=>{throw new Error("The Windows test app exited during launch")})]),await N(w,o),{snapshot:w,settle:t=>D(async()=>{let a=await i("unsettled");if(typeof a!="string")throw new Error("Invalid Windows test state");return a},t),tap:t=>m(t),fill:m,async screenshot(t){await P("powershell.exe",["-NoProfile","-NonInteractive","-Command",x],void 0,{...process.env,ONE_CAPTURE_PID:String(n),ONE_CAPTURE_FILE:h(t)})},close:l}}catch(n){let i=await u.failure(n);throw await l().catch(()=>{}),i}}}export{_ as windowsTarget};
