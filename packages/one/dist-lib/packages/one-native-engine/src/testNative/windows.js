import{access as f,mkdtemp as y}from"node:fs/promises";import{tmpdir as g}from"node:os";import{dirname as T,join as A,resolve as h}from"node:path";import{removeRetrying as E}from"../../../one-bundler/src/hostFiles.js";import{nativeTestConnection as N}from"./connection.js";import{command as v,desktopLog as I,isTestNode as P,waitForWindow as $,whenSettled as C}from"./transport.js";var O=String.raw`
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing,UIAutomationClient,UIAutomationTypes
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Capture {
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr value);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("dwmapi.dll")] public static extern int DwmFlush();
}
'@
[Capture]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$window = (Get-Process -Id $env:ONE_CAPTURE_PID).MainWindowHandle
if (!$window -or $window -ne [Capture]::GetForegroundWindow()) { throw 'Bring the test app to the front to capture it' }
[Capture]::DwmFlush() | Out-Null
$bounds = [Windows.Automation.AutomationElement]::FromHandle($window).Current.BoundingRectangle
$image = [Drawing.Bitmap]::new([int]$bounds.Width, [int]$bounds.Height)
$graphics = [Drawing.Graphics]::FromImage($image)
try {
  $graphics.CopyFromScreen([int]$bounds.Left, [int]$bounds.Top, 0, 0, $image.Size)
  $image.Save($env:ONE_CAPTURE_FILE, [Drawing.Imaging.ImageFormat]::Png)
} finally {
  $graphics.Dispose()
  $image.Dispose()
}
`;function F(e){if(process.platform!=="win32"||process.arch!=="x64")throw new Error("The Windows test target requires Windows x64");if(!e.app||e.fps||e.bundleId||e.device||e.scheme)throw new Error("The Windows test target accepts only --app <built executable>");let o=h(e.app);return async w=>{await f(o);let p=await y(A(g(),"one-test-windows-")),c=I(p),s=N("Windows"),r,l=!1;async function d(){if(!l){l=!0;try{if(await s.close(),r){let n=setTimeout(()=>r?.kill(),2500);try{if(await r.exited!==0)throw await c.failure("The Windows test app failed")}finally{clearTimeout(n)}}}finally{await E(p,{recursive:!0,force:!0})}}}try{r=Bun.spawn([o,"--software"],{cwd:T(o),env:{...process.env,LOCALAPPDATA:p,ONE_TEST_CONNECTION:s.url,ONE_TEST_PATH:w.path,ONE_TEST_APPEARANCE:w.appearance},...c.streams,windowsHide:!0});let n=r.pid,{request:i}=s,u=async()=>{let t=await i("snapshot");if(!Array.isArray(t)||!t.every(P))throw new Error("Invalid Windows test snapshot");return t},m=async(t,a)=>{await i("input",{x:t.x+t.width/2,y:t.y+t.height/2,value:a})};return await Promise.race([s.ready(),r.exited.then(()=>{throw new Error("The Windows test app exited during launch")})]),await $(u,o),{snapshot:u,settle:t=>C(async()=>{let a=await i("unsettled");if(typeof a!="string")throw new Error("Invalid Windows test state");return a},t),tap:t=>m(t),fill:m,async screenshot(t){await v("powershell.exe",["-NoProfile","-NonInteractive","-Command",O],void 0,{...process.env,ONE_CAPTURE_PID:String(n),ONE_CAPTURE_FILE:h(t)})},close:d}}catch(n){let i=await c.failure(n);throw await d().catch(()=>{}),i}}}export{F as windowsTarget};
