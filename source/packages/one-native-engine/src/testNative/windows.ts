import { access, mkdtemp } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { removeRetrying } from '@one/bundler/host-files'
import { nativeTestConnection } from './connection'
import { command, desktopLog, isTestNode, waitForWindow, whenSettled } from './transport'
import type { OpenOptions } from '../../../one-v3/src/testing/types'
import type { NativeApp, NativeOptions, TestNode } from './transport'

const capture = String.raw`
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
`

export function windowsTarget(config: NativeOptions) {
  if (process.platform !== 'win32' || process.arch !== 'x64')
    throw new Error('The Windows test target requires Windows x64')
  if (!config.app || config.fps || config.bundleId || config.device || config.scheme)
    throw new Error('The Windows test target accepts only --app <built executable>')
  const executable = resolve(config.app)
  return async (options: OpenOptions): Promise<NativeApp> => {
    await access(executable)
    const root = await mkdtemp(join(tmpdir(), 'one-test-windows-'))
    const log = desktopLog(root)
    const connection = nativeTestConnection('Windows')
    let app: Bun.Subprocess | undefined
    let closed = false
    async function close() {
      if (closed) return
      closed = true
      try {
        await connection.close()
        if (app) {
          const timer = setTimeout(() => app?.kill(), 2500)
          try {
            if ((await app.exited) !== 0)
              throw await log.failure('The Windows test app failed')
          } finally {
            clearTimeout(timer)
          }
        }
      } finally {
        await removeRetrying(root, { recursive: true, force: true })
      }
    }
    try {
      app = Bun.spawn([executable, '--software'], {
        cwd: dirname(executable),
        env: {
          ...process.env,
          LOCALAPPDATA: root,
          ONE_TEST_CONNECTION: connection.url,
          ONE_TEST_PATH: options.path,
          ONE_TEST_APPEARANCE: options.appearance,
        },
        ...log.streams,
      })
      const pid = app.pid
      const { request } = connection
      const snapshot = async () => {
        const nodes = await request('snapshot')
        if (!Array.isArray(nodes) || !nodes.every(isTestNode))
          throw new Error('Invalid Windows test snapshot')
        return nodes
      }
      const input = async (node: TestNode, value?: string) => {
        await request('input', {
          x: node.x + node.width / 2,
          y: node.y + node.height / 2,
          value,
        })
      }
      await Promise.race([
        connection.ready(),
        app.exited.then(() => {
          throw new Error('The Windows test app exited during launch')
        }),
      ])
      await waitForWindow(snapshot, executable)
      return {
        snapshot,
        settle: (timeoutMs) =>
          whenSettled(async () => {
            const left = await request('unsettled')
            if (typeof left !== 'string') throw new Error('Invalid Windows test state')
            return left
          }, timeoutMs),
        tap: (node) => input(node),
        fill: input,
        async screenshot(file) {
          await command(
            'powershell.exe',
            ['-NoProfile', '-NonInteractive', '-Command', capture],
            undefined,
            {
              ...process.env,
              ONE_CAPTURE_PID: String(pid),
              ONE_CAPTURE_FILE: resolve(file),
            },
          )
        },
        close,
      }
    } catch (error) {
      const failure = await log.failure(error)
      await close().catch(() => {})
      throw failure
    }
  }
}
