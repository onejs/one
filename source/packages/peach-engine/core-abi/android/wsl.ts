import { execFileSync } from 'node:child_process'
import { posix } from 'node:path'
import { posixSeparators } from '@one/bundler/host-paths'

// a Windows drive path as WSL mounts the drive: C:\Users\dev is <root>c/Users/dev
export function wslPath(windowsPath: string, mountRoot: string) {
  const path = posixSeparators(windowsPath)
  const drive = /^([A-Za-z]):(?:\/|$)/.exec(path)
  if (!drive)
    throw new Error(
      `WSL reaches a Windows file only by its drive path, not ${windowsPath}`,
    )
  const segments = path.slice(2).split('/')
  return posix.join(mountRoot, drive[1]!.toLowerCase(), ...segments)
}

let mountRoot: string | undefined

// the folder WSL mounts each drive under, /mnt/ unless /etc/wsl.conf moves it
export function wslMountRoot() {
  if (mountRoot !== undefined) return mountRoot
  let drive: string
  try {
    // runner-toolchain-platform: win32
    drive = execFileSync('wsl.exe', ['--exec', 'wslpath', '-u', 'C:\\'], {
      encoding: 'utf8',
      stdio: ['ignore', 'pipe', 'pipe'],
      windowsHide: true,
    }).trim()
  } catch (cause) {
    throw new Error(
      'Building for Android on Windows runs One’s Linux compiler in WSL 2. Install it with `wsl --install`.',
      { cause },
    )
  }
  if (!/^\/.*c\/?$/.test(drive))
    throw new Error(`WSL mounts C: at ${drive}, which names no drive folder`)
  mountRoot = drive.replace(/c\/?$/, '')
  return mountRoot
}
