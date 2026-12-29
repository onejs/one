import { accessSync, constants, readdirSync, statSync } from 'node:fs'

export type HeadlessHost = {
  platform: NodeJS.Platform
  env: Readonly<Record<string, string | undefined>>
  // a window server a headed browser can connect to
  display: boolean
  // a hardware GPU a headed browser would render on
  gpu: boolean
  // headless linux GPU hosts present webgpu swapchains through a virtual x11 display
  // without claiming a desktop monitor for interactive browser opens.
  virtualDisplay?: string
}

// the one place every launcher decides headless versus headed.
// an explicit request for headless always wins. an explicit request for headed
// is honored only on a host that can show a window and has a GPU; elsewhere a
// headed browser either fails to start or renders in software slower than the
// headless shell. with no request, agents and CI run headless and a person at a
// desktop gets a window.
export function resolveHeadless(
  requested: 'headless' | 'headed' | undefined,
  host: HeadlessHost = currentHeadlessHost(),
): boolean {
  if (requested === 'headless') return true
  if (!host.display || !host.gpu) return true
  if (requested === 'headed') return false
  return runsUnattended(host)
}

// an agent session or CI run. it takes no person's settings: its launch URL carries
// defaultSettings, so the page keeps schema defaults in memory and never reads or
// writes the shared config.json.
export function runsUnattended(host: HeadlessHost = currentHeadlessHost()): boolean {
  return Boolean(host.env.TM_SESSION || host.env.CI || host.env.GITHUB_ACTIONS)
}

export function currentHeadlessHost(
  platform: NodeJS.Platform = process.platform,
  env: Readonly<Record<string, string | undefined>> = process.env,
): HeadlessHost {
  const gpu = hostHasGpu(platform)
  const virtualDisplay = hostVirtualDisplay(platform, env, gpu)
  return {
    platform,
    env,
    display: hostHasDisplay(platform, env),
    gpu,
    ...(virtualDisplay ? { virtualDisplay } : {}),
  }
}

// dedicated high display clear of xvfb-run's default SERVERNUM=99 auto-search.
const LINUX_VIRTUAL_GPU_DISPLAY = ':199'

function hostVirtualDisplay(
  platform: NodeJS.Platform,
  env: Readonly<Record<string, string | undefined>>,
  gpu: boolean,
): string | undefined {
  if (platform !== 'linux' || !gpu || env.DISPLAY || env.WAYLAND_DISPLAY) {
    return undefined
  }
  const socket = `/tmp/.X11-unix/X${LINUX_VIRTUAL_GPU_DISPLAY.slice(1)}`
  return safe(() => {
    accessSync(socket, constants.R_OK | constants.W_OK)
    return statSync(socket).isSocket() ? LINUX_VIRTUAL_GPU_DISPLAY : undefined
  }, undefined)
}

function hostHasDisplay(
  platform: NodeJS.Platform,
  env: Readonly<Record<string, string | undefined>>,
): boolean {
  if (platform === 'linux') return Boolean(env.DISPLAY || env.WAYLAND_DISPLAY)
  // no console user means loginwindow only: no window server session to join
  if (platform === 'darwin') return safe(() => statSync('/dev/console').uid !== 0, false)
  return true
}

function hostHasGpu(platform: NodeJS.Platform): boolean {
  if (platform !== 'linux') return true
  // a render node can be visible even when this user can't open it.
  const usable = (device: string) =>
    safe(() => {
      accessSync(device, constants.R_OK | constants.W_OK)
      return statSync(device).isCharacterDevice()
    }, false)
  return (
    safe(() => readdirSync('/dev/dri'), []).some(
      (name) => name.startsWith('renderD') && usable(`/dev/dri/${name}`),
    ) || usable('/dev/nvidiactl')
  )
}

// a probe that cannot read the host reports the host lacks the capability
function safe<T>(read: () => T, fallback: T): T {
  try {
    return read()
  } catch {
    return fallback
  }
}
