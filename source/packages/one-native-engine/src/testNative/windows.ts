import { access, mkdtemp, readFile, rm } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { nativeTestConnection } from './connection'
import { command, isTestNode, waitForWindow, whenSettled } from './transport'
import type { OpenOptions } from '../../../one-v3/src/testing/types'
import type { NativeApp, NativeOptions, TestNode } from './transport'

const capture = String.raw`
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
    const log = join(root, 'app.log')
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
              throw new Error(
                (await readFile(log, 'utf8')).trim() || 'The Windows test app failed',
              )
          } finally {
            clearTimeout(timer)
          }
        }
      } finally {
        await rm(root, { recursive: true, force: true })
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
        stdout: Bun.file(log),
        stderr: Bun.file(log),
        windowsHide: true,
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
      const details = await readFile(log, 'utf8').catch(() => '')
      await close().catch(() => {})
      if (details.trim()) throw new Error(details.trim(), { cause: error })
      throw error
    }
  }
}
