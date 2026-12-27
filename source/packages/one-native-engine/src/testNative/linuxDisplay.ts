import { readFile, readdir, writeFile } from 'node:fs/promises'
import { join } from 'node:path'
import { setTimeout } from 'node:timers/promises'

export async function waitForLinux<T>(
  description: string,
  check: () => Promise<T | undefined>,
) {
  const deadline = performance.now() + 15_000
  while (performance.now() < deadline) {
    const result = await check()
    if (result !== undefined) return result
    await setTimeout(50)
  }
  throw new Error('Timed out waiting for ' + description)
}

// concurrent Dawn adapters can crash while enumerating unused hardware drivers.
export const linuxTestVulkanDriver = () =>
  process.env.VK_DRIVER_FILES ??
  process.env.VK_ICD_FILENAMES ??
  '/usr/share/vulkan/icd.d/lvp_icd.json'

export async function startLinuxDisplay(root: string) {
  const env = {
    ...process.env,
    XDG_RUNTIME_DIR: root,
    XDG_CONFIG_HOME: join(root, 'config'),
    XDG_DATA_HOME: join(root, 'data'),
    XDG_STATE_HOME: join(root, 'state'),
    WLR_BACKENDS: 'headless',
    WLR_RENDERER: 'pixman',
    GDK_BACKEND: 'wayland',
    GSK_RENDERER: 'cairo',
    VK_DRIVER_FILES: linuxTestVulkanDriver(),
    LP_NUM_THREADS: process.env.LP_NUM_THREADS ?? '4',
  }
  const config = join(root, 'sway.conf')
  const log = join(root, 'sway.log')
  await writeFile(
    config,
    'xwayland disable\ndefault_border none\noutput HEADLESS-1 mode 1024x768\nfor_window [shell="xdg_shell"] fullscreen enable\n',
  )
  await writeFile(log, '')
  const sway = Bun.spawn(['sway', '--config', config], {
    env,
    stdout: 'ignore',
    stderr: Bun.file(log),
    windowsHide: true,
  })
  async function close() {
    if (sway.exitCode === null && sway.signalCode === null) sway.kill()
    await sway.exited
  }
  try {
    return await waitForLinux('Sway sockets', async () => {
      if (sway.exitCode !== null || sway.signalCode !== null)
        throw new Error((await readFile(log, 'utf8')).trim() || 'Sway exited')
      const entries = await readdir(root)
      const display = entries.find((entry) => /^wayland-\d+$/.test(entry))
      const socket = entries.find((entry) => /^sway-ipc\..*\.sock$/.test(entry))
      if (display && socket)
        return {
          env: { ...env, WAYLAND_DISPLAY: display },
          socket: join(root, socket),
          close,
        }
    })
  } catch (error) {
    await close()
    throw error
  }
}
