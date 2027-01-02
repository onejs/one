// canonical playwright chrome reaper for any launcher that can be killed
// mid-run (the wave kicker, deploy/runtime validators, probe loops).
//
// playwright's `browser.close()` does NOT reliably reap the chrome process tree
// when the launching node process is killed (a TaskStop SIGTERM, or — under
// OOM — `close()` hangs and node gets SIGKILLed): chrome's gpu/renderer/network
// children reparent to init and survive. a launcher run repeatedly inside a
// long-lived agent session accumulates them — one 4h session leaked ~200
// chromes and drove the machine to 0.2GB-free swap-thrash, which then MIMICS
// every Zero infra failure (zero-cache timeouts, CVR resets, replica drift)
// and burns a night on confounded RCAs. install this on every launcher.
//
// the prior implementation tracked chrome by `pgrep -f ms-playwright/chromium`
// — that filter never matched a system Chrome launch and so was a no-op in the
// default path, leaking the renderer + gpu tree on every aborted launch and
// pegging CPU box-wide (real-world incident 2026-06-20). the fix: track the
// browser's own root pid through BrowserServer.process() or Chromium's
// SystemInfo.getProcessInfo CDP endpoint, then recursively SIGKILL its tree.
// playwright Browser does not expose process(), so a Browser launch must use
// the CDP path; a persistent context reaches the Browser through browser().
//
// CAUTION for manual cleanup: do NOT reap a stray canvas with
// `pgrep -f sootsim-playwright-host` (or any shared profile-prefix match). that
// mkdtemp prefix is shared by EVERY agent's playwright-driver canvas, so a
// naive kill hits co-tenant sessions' live sims, not just yours (near-incident
// 2026-07-08: a cleanup pass targeted another session's active verify canvas).
// this reaper and the CLI driver both key on the UNIQUE mkdtemp'd profile dir
// plus an owner-pid watchdog precisely to avoid that. if a launcher used
// launchReaped it already self-reaps on exit; if you must reap by hand, match
// your own launch's full profile dir, never the prefix.
//
// DO NOT retry-loop a launcher against a wedged or slow target. each aborted /
// timed-out launch spawns a fresh browser tree — under
// the bundled chromium_headless_shell that is a software-render process per
// attempt, and a pile of them pegs every core faster than the reaper can catch
// them (repeated launch retries against a wedged
// mobile stack spawned headless_shells that outran the reap and drove a load
// emergency). a connect-timeout means STOP and diagnose (load, stack health,
// does the bundle/engine even boot), never retry the open; reuse ONE persistent
// sim tab + reload, and launch GPU Chrome for Testing, not headless_shell.

import * as childProcess from 'node:child_process'
import { execFileSync, execSync, spawnSync } from 'node:child_process'
import { randomUUID } from 'node:crypto'
import * as fs from 'node:fs'
import * as os from 'node:os'
import * as path from 'node:path'
import { acquireChromiumAdmission, readChromiumQueue } from './chromium-admission.ts'
import { currentHeadlessHost, resolveHeadless } from './headless-policy.ts'
import { startLaunchDeadline } from './launch-deadline.ts'
import { listProcessChildren } from './process-group.ts'
import { windowsProcessLines } from './process-table.ts'

export type BrowserLaunchRuntime = {
  platform: NodeJS.Platform
  gpu?: boolean
  virtualDisplay?: string
  env: Readonly<Record<string, string | undefined>>
}

// keep native Dawn's Vulkan loader configuration out of Chromium's SwiftShader process.
export const LINUX_VULKAN_DRIVER_ENV = ['VK_DRIVER_FILES', 'VK_ICD_FILENAMES']

// keep chromium's main process in the caller's cgroup with its children.
export const LINUX_CHROME_SCOPE_ENV = {
  DBUS_SESSION_BUS_ADDRESS: 'unix:path=/nonexistent/chrome-session-bus',
}

// headless and CI launches use synthetic media devices so disposable checks
// never touch the host Mac's physical camera or microphone (which triggers
// macOS TCC prompts/denials under hardened-runtime runners).
export const UNATTENDED_MEDIA_CHROME_ARGS = [
  '--use-fake-device-for-media-stream',
  '--use-fake-ui-for-media-stream',
] as const

export function unattendedMediaChromeArgs(
  opts: Record<string, unknown> = {},
  runtime: BrowserLaunchRuntime = currentRuntime(),
): string[] {
  const headless = opts.headless !== false
  const ci = Boolean(runtime.env.CI || runtime.env.GITHUB_ACTIONS)
  if (!headless && !ci) return []
  // the fake chooser selects a monitor stream that cannot be restricted to an element.
  const tabCapture =
    Array.isArray(opts.args) && opts.args.includes('--auto-accept-this-tab-capture')
  return tabCapture
    ? [UNATTENDED_MEDIA_CHROME_ARGS[0]]
    : [...UNATTENDED_MEDIA_CHROME_ARGS]
}

export type BrowserLaunchPolicy = {
  runtime?: BrowserLaunchRuntime
  processCommand?: (pid: number) => string
  processIdentity?: (pid: number) => string | null
  admission?: ChromiumLaunchAdmission
  // a published simulator on a user's machine renders the way its sim host
  // does: GPU-less Linux and Windows servers use the bundled browser in
  // software, a Mac requires its GPU. unset keeps softwareChromeAllowed.
  software?: boolean
  // only the CLI provisioner selects an executable after platform policy.
  provisionedExecutable?: string
}

export type ChromiumLaunchAdmission = {
  signal: AbortSignal
  acquire: () => Promise<() => void>
}

export function reserveChromiumAdmission(signal?: AbortSignal): Promise<() => void> {
  return acquireChromiumAdmission({
    fs,
    os,
    path,
    childProcess,
    label: process.argv.slice(1, 3).join(' '),
    readQueue: readChromiumQueue,
    signal,
  })
}

type BrowserCdpSession = {
  send: (method: string) => Promise<unknown>
  detach?: () => Promise<void>
}

const discoveredChromePids = new WeakMap<object, number>()
type TrackedProcess = {
  pid: number
  identity: string
  readIdentity: (pid: number) => string | null
}

const discoveredChromeProcesses = new WeakMap<object, TrackedProcess>()
const reapPids = new Map<number, TrackedProcess>()
let installed = false

// shape just enough of playwright's Browser to read its root chrome pid. we
// keep this loose so launchReaped's generic stays compatible with both Browser
// and BrowserContext returns (the latter is what launchPersistentContext gives).
type WithProcess = {
  process?: () => { pid?: number } | null
  on?: (event: string, fn: () => void) => unknown
  browser?: () => WithProcess | null
  close?: () => Promise<void> | void
  kill?: () => Promise<void> | void
  newBrowserCDPSession?: () => Promise<BrowserCdpSession>
}

function currentRuntime(): BrowserLaunchRuntime {
  return currentHeadlessHost()
}

// a caller that asks for a window (headless: false) gets one only on a host
// that can show it; software chromium never draws a window worth watching.
function withHostHeadless(
  opts: Record<string, unknown>,
  runtime: BrowserLaunchRuntime,
  software: boolean,
): Record<string, unknown> {
  if (opts.headless !== false) return opts
  const host = currentHeadlessHost(runtime.platform, runtime.env)
  const headless = software || resolveHeadless('headed', host)
  return headless ? { ...opts, headless: true } : opts
}

function processCommand(pid: number): string {
  if (process.platform === 'win32')
    return windowsProcessLines(`ProcessId=${pid}`, '$_.CommandLine').join('\n')
  return execFileSync('/bin/ps', ['-p', String(pid), '-o', 'command='], {
    encoding: 'utf8',
  }).trim()
}

export function processIdentity(pid: number): string | null {
  try {
    if (process.platform === 'win32')
      return (
        windowsProcessLines(
          `ProcessId=${pid}`,
          "$_.CreationDate.ToUniversalTime().ToString('o') + ' ' + $_.CommandLine",
        ).join('\n') || null
      )
    const identity = execFileSync(
      '/bin/ps',
      ['-p', String(pid), '-o', 'lstart=', '-o', 'command='],
      { encoding: 'utf8' },
    ).trim()
    return identity || null
  } catch {
    return null
  }
}

function hasLinuxGpuDisplay(runtime: BrowserLaunchRuntime): boolean {
  return runtime.gpu === true && Boolean(runtime.env.DISPLAY || runtime.virtualDisplay)
}

// conformance proofs compare pixels against stored software baselines unless
// a caller explicitly selects another compositor backend.
function managedLinuxPictureProof(runtime: BrowserLaunchRuntime): boolean {
  return (
    Boolean(runtime.env.PEACH_CONFORMANCE_SHELL || runtime.env.CONFORMANCE_PROOF_DIR) &&
    !runtime.env.PEACH_TEST_COMPOSITOR_BACKEND
  )
}

// Linux hosts with no hardware GPU use Playwright's software Chromium.
// explicit virtual host modes also use it: a provisioned GPU-less beast host
// (CONTRAST_GPU_LESS_HOST), the cf-factory container, a run whose compositor
// draws in the native linux host (PEACH_NATIVE_COMPOSITOR=1), and managed
// picture proofs. remote Linux builders and self-hosted GitHub Actions Linux
// runners use the hardware GPU when a usable GPU and X11 display are present.
export function softwareChromeAllowed(
  runtime: BrowserLaunchRuntime = currentRuntime(),
): boolean {
  if (runtime.platform !== 'linux') return false
  if (
    runtime.gpu === false ||
    runtime.env.CONTRAST_GPU_LESS_HOST === '1' ||
    runtime.env.CONTRAST_CF_FACTORY_CONTAINER === '1' ||
    runtime.env.PEACH_NATIVE_COMPOSITOR === '1' ||
    managedLinuxPictureProof(runtime)
  ) {
    return true
  }
  if (
    (runtime.env.TM_EXEC_ADMITTED === '1' && Boolean(runtime.env.LINUX_BUILD_SCOPE)) ||
    runtime.env.CONTRAST_REMOTE_BUILD === 'linux' ||
    (runtime.env.GITHUB_ACTIONS === 'true' && runtime.env.RUNNER_OS === 'Linux')
  ) {
    return !hasLinuxGpuDisplay(runtime)
  }
  // ozone headless on linux drops webgpu offscreencanvas swapchains with zero-copy;
  // a gpu linux host without any display falls back to software rather than blanking.
  if (
    runtime.gpu === true &&
    !runtime.env.DISPLAY &&
    !runtime.env.WAYLAND_DISPLAY &&
    !runtime.virtualDisplay
  ) {
    return true
  }
  return false
}

function isSoftwareRendererArgument(value: unknown): boolean {
  const arg = String(value)
  return (
    /^--disable-gpu(?:=.*)?$/i.test(arg) ||
    /^--enable-unsafe-swiftshader(?:=.*)?$/i.test(arg) ||
    /^--use-angle=(?:swiftshader|swiftshader-webgl)$/i.test(arg) ||
    /^--use-gl=swiftshader$/i.test(arg)
  )
}

function softwareRendererArgumentInText(command: string): string | null {
  const unsafe = command.match(
    /(?:^|\s)(--disable-gpu(?:=[^\s]+)?|--enable-unsafe-swiftshader(?:=[^\s]+)?|--use-angle=(?:swiftshader|swiftshader-webgl)|--use-gl=swiftshader)(?=\s|$)/i,
  )
  return unsafe?.[1] ?? null
}

function expectedAngle(platform: NodeJS.Platform): string {
  if (platform === 'darwin') return 'metal'
  if (platform === 'linux') return 'vulkan'
  return 'default'
}

// validate the argv Chrome actually received. this catches launch wrappers or
// Playwright defaults that mutate the options after gpuChromeLaunchOptions.
export function assertGpuBrowserCommand(
  command: string,
  runtime: BrowserLaunchRuntime = currentRuntime(),
): void {
  if (softwareChromeAllowed(runtime)) return
  const unsafe = softwareRendererArgumentInText(command)
  if (unsafe) {
    throw new Error(
      `[reap-browser] refused software-rendering Chrome process argument ${unsafe}`,
    )
  }
  const angle = expectedAngle(runtime.platform)
  const args = command.split(/\s+/)
  if (!args.includes(`--use-angle=${angle}`) || !args.includes('--enable-gpu')) {
    throw new Error(
      `[reap-browser] Chrome process did not retain the required ${angle} GPU arguments`,
    )
  }
  for (const name of ['--enable-features=', '--disable-features=']) {
    const lists = args
      .filter((arg) => arg.startsWith(name))
      .map((arg) => arg.slice(name.length).split(',').filter(Boolean))
    const kept = new Set(lists.at(-1) ?? [])
    const dropped = lists
      .slice(0, -1)
      .flat()
      .filter((feature) => !kept.has(feature))
    if (dropped.length > 0) {
      throw new Error(
        `[reap-browser] Chrome keeps only its last ${name.slice(0, -1)} switch, which dropped ${dropped.join(',')}`,
      )
    }
  }
  if (
    runtime.platform === 'darwin' &&
    command.includes('/Applications/Google Chrome.app/')
  ) {
    throw new Error(
      "[reap-browser] refused the user's installed Google Chrome; use Playwright channel chromium",
    )
  }
}

function collectGpuRendererStrings(info: unknown): string[] {
  if (!info || typeof info !== 'object') return []
  const record = info as Record<string, unknown>
  const gpu = record.gpu
  if (!gpu || typeof gpu !== 'object') return []
  const gpuRecord = gpu as Record<string, unknown>
  const values: string[] = []
  const aux = gpuRecord.auxAttributes
  if (aux && typeof aux === 'object') {
    for (const value of Object.values(aux)) {
      if (typeof value === 'string') values.push(value)
    }
  }
  const devices = gpuRecord.devices
  if (Array.isArray(devices)) {
    for (const device of devices) {
      if (!device || typeof device !== 'object') continue
      for (const value of Object.values(device)) {
        if (typeof value === 'string') values.push(value)
      }
    }
  }
  return values
}

function browserProcessPid(info: unknown): number | null {
  if (!info || typeof info !== 'object') return null
  const record = info as Record<string, unknown>
  if (!Array.isArray(record.processInfo)) return null
  for (const entry of record.processInfo) {
    if (!entry || typeof entry !== 'object') continue
    const processInfo = entry as Record<string, unknown>
    if (
      processInfo.type === 'browser' &&
      typeof processInfo.id === 'number' &&
      Number.isInteger(processInfo.id) &&
      processInfo.id > 0
    ) {
      return processInfo.id
    }
  }
  return null
}

// validate the renderer Chrome reports over CDP, not only its requested flags.
// metal is mandatory on local macOS because a valid-looking argv can still
// initialize ANGLE's CPU renderer.
export function assertGpuRendererInfo(
  info: unknown,
  runtime: BrowserLaunchRuntime = currentRuntime(),
): void {
  if (softwareChromeAllowed(runtime)) return
  const renderers = collectGpuRendererStrings(info)
  const summary = renderers.join(' | ')
  if (!summary || /swiftshader|llvmpipe|software rasterizer/i.test(summary)) {
    throw new Error(
      `[reap-browser] Chrome reported a software renderer${summary ? `: ${summary}` : ''}`,
    )
  }
  if (runtime.platform === 'darwin' && !/metal/i.test(summary)) {
    throw new Error(
      `[reap-browser] Chrome did not report an ANGLE Metal renderer: ${summary}`,
    )
  }
}

export function rootChromePid(b: unknown): number | null {
  if (b && typeof b === 'object') {
    const discovered = discoveredChromePids.get(b)
    if (discovered !== undefined) return discovered
  }
  const w = b as WithProcess
  // direct: BrowserServer exposes .process() → ChildProcess (with .pid)
  if (w && typeof w.process === 'function') {
    try {
      const p = w.process()
      if (p && typeof p.pid === 'number' && p.pid > 0) return p.pid
    } catch {}
  }
  // indirect: a BrowserContext from launchPersistentContext keeps its browser
  // handle on .browser(); reach through it to the chrome root.
  if (w && typeof w.browser === 'function') {
    try {
      const child = w.browser()
      if (child) return rootChromePid(child)
    } catch {}
  }
  return null
}

// recursively SIGKILL pid and all its descendants. chrome's helpers
// (gpu/renderer/utility) are not all children of one pid and some spawn after
// launch, so we walk the tree at reap time to catch them all. postorder: kill
// children BEFORE the root so reparenting can't strand them.
export function killTree(pid: number): void {
  if (process.platform === 'win32') {
    // runner-toolchain-platform: win32
    spawnSync('taskkill', ['/PID', String(pid), '/T', '/F'], {
      stdio: 'ignore',
      windowsHide: true,
    })
    return
  }
  let kids: number[] = []
  try {
    kids = listProcessChildren([pid])
  } catch {
    // no children
  }
  for (const k of kids) killTree(k)
  try {
    process.kill(pid, 'SIGKILL')
  } catch {
    // already dead
  }
}

function killOwnedTree(tracked: TrackedProcess): void {
  if (tracked.readIdentity(tracked.pid) !== tracked.identity) return
  killTree(tracked.pid)
}

function trackReapPid(
  pid: number,
  readIdentity: (pid: number) => string | null = processIdentity,
): TrackedProcess | null {
  const identity = readIdentity(pid)
  if (identity === null) return null
  const current = reapPids.get(pid)
  if (current?.identity === identity && current.readIdentity === readIdentity) {
    return current
  }
  const tracked = { pid, identity, readIdentity }
  reapPids.set(pid, tracked)
  installReaper()
  return tracked
}

function untrackReapPid(tracked: TrackedProcess): void {
  if (reapPids.get(tracked.pid) === tracked) reapPids.delete(tracked.pid)
}

function browserControl(b: unknown): WithProcess | null {
  const candidate = b as WithProcess
  if (!candidate || typeof candidate !== 'object') return null
  if (
    typeof candidate.newBrowserCDPSession === 'function' ||
    typeof candidate.process === 'function'
  ) {
    return candidate
  }
  if (typeof candidate.browser !== 'function') return null
  try {
    const browser = candidate.browser()
    return browser ? browserControl(browser) : null
  } catch {
    return null
  }
}

function registerChromePid(
  browser: unknown,
  control: WithProcess,
  pid: number,
  readIdentity: (pid: number) => string | null = processIdentity,
): void {
  if (browser && typeof browser === 'object') discoveredChromePids.set(browser, pid)
  discoveredChromePids.set(control, pid)
  const tracked = trackReapPid(pid, readIdentity)
  if (tracked === null) return
  if (browser && typeof browser === 'object') {
    discoveredChromeProcesses.set(browser, tracked)
  }
  discoveredChromeProcesses.set(control, tracked)
}

async function discoverChromePid(browser: unknown): Promise<number | null> {
  const known = rootChromePid(browser)
  if (known !== null) return known
  const control = browserControl(browser)
  if (!control || typeof control.newBrowserCDPSession !== 'function') return null
  const session = await control.newBrowserCDPSession()
  try {
    const pid = browserProcessPid(await session.send('SystemInfo.getProcessInfo'))
    if (pid === null) return null
    registerChromePid(browser, control, pid)
    return pid
  } finally {
    await session.detach?.()
  }
}

async function rejectLaunchedBrowser(browser: unknown): Promise<void> {
  const tracked =
    browser && typeof browser === 'object'
      ? discoveredChromeProcesses.get(browser)
      : undefined
  if (tracked) {
    killOwnedTree(tracked)
    untrackReapPid(tracked)
    return
  }
  const candidate = browser as WithProcess
  if (candidate && typeof candidate.close === 'function') {
    try {
      await candidate.close()
    } catch {}
  }
}

async function validateLaunchedGpuBrowser<B>(
  browser: B,
  runtime: BrowserLaunchRuntime,
  rendererTarget?: (browser: B) => Promise<unknown>,
  commandForPid: (pid: number) => string = processCommand,
  readIdentity: (pid: number) => string | null = processIdentity,
): Promise<void> {
  if (softwareChromeAllowed(runtime)) return
  const root = rootChromePid(browser)
  const launchedControl = browserControl(browser)
  if (root !== null && launchedControl) {
    registerChromePid(browser, launchedControl, root, readIdentity)
  }
  if (root !== null && (runtime.platform === 'darwin' || runtime.platform === 'linux')) {
    assertGpuBrowserCommand(commandForPid(root), runtime)
  }

  const rendererBrowser = rendererTarget ? await rendererTarget(browser) : browser
  const control = browserControl(rendererBrowser)
  if (control && typeof control.newBrowserCDPSession === 'function') {
    const session = await control.newBrowserCDPSession()
    try {
      const pid = browserProcessPid(await session.send('SystemInfo.getProcessInfo'))
      if (pid === null) {
        throw new Error('[reap-browser] Chrome did not report its browser process id')
      }
      registerChromePid(browser, control, pid, readIdentity)
      if (rendererBrowser && typeof rendererBrowser === 'object') {
        discoveredChromePids.set(rendererBrowser, pid)
      }
      if (runtime.platform === 'darwin' || runtime.platform === 'linux') {
        assertGpuBrowserCommand(commandForPid(pid), runtime)
      }
      assertGpuRendererInfo(await session.send('SystemInfo.getInfo'), runtime)
      return
    } finally {
      await session.detach?.()
    }
  }

  throw new Error('[reap-browser] could not validate the launched Chrome GPU renderer')
}

// claim before launching and handle SIGINT, SIGTERM and SIGHUP. the owner
// closes the browser after its asynchronous cleanup; signal termination does
// not run the process-exit sweep.
let signalShutdownClaimed = false
export function claimSignalShutdown(): void {
  signalShutdownClaimed = true
}

function withClaimedSignalShutdown(
  opts: Record<string, unknown>,
): Record<string, unknown> {
  // the owner keeps the browser alive until asynchronous shutdown finishes.
  return signalShutdownClaimed
    ? { ...opts, handleSIGINT: false, handleSIGTERM: false, handleSIGHUP: false }
    : opts
}

function installReaper(): void {
  if (installed) return
  installed = true
  const reap = () => {
    for (const tracked of reapPids.values()) killOwnedTree(tracked)
  }
  // node runs every listener for a signal in ONE synchronous pass, so a
  // process.exit in here terminates the process before any later listener
  // runs and before any awaited work in one gets a turn of the event loop. that
  // silently destroyed the evidence of every killed wave: the driver's own
  // handler is registered after this one, so it never ran, and the run ended
  // with no closeout, no verdict, and a leaked wave lock. reaping first
  // would be just as wrong for a claimed shutdown, since closeout still needs
  // the browser for its final capture. the exit sweep below covers both cases,
  // including the driver's hard-exit fallback.
  // a signalled run did not succeed: a crashed app thread ends its capture this way.
  if (!signalShutdownClaimed) {
    process.on('SIGTERM', () => {
      reap()
      process.exit(143)
    })
    process.on('SIGINT', () => {
      reap()
      process.exit(130)
    })
  }
  process.on('exit', reap)
}

// wrap a `chromium.launch(...)` so its chrome tree is force-reaped if this
// process is killed mid-run, AND hand back a `reapNow()` that force-reaps THIS
// launch's tree on demand. tracks by the browser's own root pid — works for
// Chrome for Testing, bundled playwright chromium, AND launchPersistentContext
// (we reach through context.browser()). when the root
// pid can't be obtained (very old playwright, unusual launcher), launch still
// returns successfully — the wrapper just installs no reaper, and the caller's
// browser.close() / process exit is the only teardown (same as no wrap).
//
//   const { browser, reapNow } = await launchReapedScoped(() => chromium.launch())
export async function launchReapedScoped<T>(
  launch: () => Promise<T>,
  readIdentity: (pid: number) => string | null = processIdentity,
  admission?: ChromiumLaunchAdmission,
): Promise<{ browser: T; reapNow: () => void }> {
  // every reaped launch takes a host-wide chromium slot until it closes
  const releaseAdmission = await (admission
    ? admission.acquire()
    : reserveChromiumAdmission())
  let browser: T
  try {
    admission?.signal.throwIfAborted()
    browser = await launch()
    if (admission?.signal.aborted) {
      await rejectLaunchedBrowser(browser)
      admission.signal.throwIfAborted()
    }
  } catch (err) {
    releaseAdmission()
    throw err
  }
  const mine = new Set<TrackedProcess>()
  let closed = false
  const reapNow = () => {
    closed = true
    for (const tracked of mine) {
      killOwnedTree(tracked)
      untrackReapPid(tracked)
    }
    mine.clear()
    admission?.signal.removeEventListener('abort', reapNow)
    releaseAdmission()
  }
  // subscribe before asynchronous pid discovery: a browser can disconnect
  // during CDP discovery while its launching process remains alive.
  const evented = browserControl(browser) ?? (browser as WithProcess)
  if (typeof evented.on === 'function') {
    const disconnectEvent =
      typeof evented.newBrowserCDPSession === 'function' ? 'disconnected' : 'close'
    evented.on(disconnectEvent, reapNow)
  }
  admission?.signal.addEventListener('abort', reapNow, { once: true })
  if (admission?.signal.aborted) reapNow()

  let root = rootChromePid(browser)
  if (root === null && !closed) {
    try {
      root = await discoverChromePid(browser)
    } catch {
      root = null
    }
  }
  if (root != null) {
    const tracked = trackReapPid(root, readIdentity)
    if (tracked !== null) mine.add(tracked)
  }
  if (closed) {
    reapNow()
    admission?.signal.throwIfAborted()
    throw new Error('[reap-browser] browser disconnected during launch')
  }
  return { browser, reapNow }
}

//   const browser = await launchReaped(() => chromium.launch({ headless: true }))
export async function launchReaped<T>(
  launch: () => Promise<T>,
  readIdentity: (pid: number) => string | null = processIdentity,
  admission?: ChromiumLaunchAdmission,
): Promise<T> {
  const { browser } = await launchReapedScoped(launch, readIdentity, admission)
  return browser
}

// force the platform-native ANGLE backend so real Chrome actually binds the
// GPU. headless Chrome for Testing still picks SwiftShader for WebGL/CanvasKit
// workloads unless --use-angle points at a real backend, and playwright
// additionally injects --enable-unsafe-swiftshader as a default arg, which lets
// that fallback happen silently. three of those software-rendering chromes
// pegged the box at load 54-148 on 2026-07-05 (the factory
// headless-runtime-host path). same recipe as
// packages/peach-engine/test/playwright-shared-browser.ts gpuArgsForPlatform.
// exported for launchers that can't route through platformChromeLaunch (the root
// playwright.config.ts builds static launchOptions) but must apply the same
// GPU-or-fail-loud policy.
export function gpuChromeArgs(platform: NodeJS.Platform = process.platform): string[] {
  const angle = expectedAngle(platform)
  return [
    // graphite needs webgpu even in headless chrome.
    '--enable-unsafe-webgpu',
    `--use-angle=${angle}`,
    '--enable-gpu',
    '--enable-gpu-rasterization',
    '--enable-zero-copy',
    '--ignore-gpu-blocklist',
    // angle selects vulkan for webgl. webgpu needs chrome's vulkan feature too.
    // concurrent x11 windows on a virtual display overlap, so keep occluded renderers active.
    ...(platform === 'linux'
      ? [
          UNHINTED_TEXT,
          '--disable-backgrounding-occluded-windows',
          '--disable-renderer-backgrounding',
          '--enable-features=Vulkan',
        ]
      : []),
  ]
}

// headless linux hints glyph outlines to whole pixels, which spreads page text
// apart in every capture; unhinted text matches what macOS users see
const UNHINTED_TEXT = '--font-render-hinting=none'

// chrome keeps only the LAST --enable-features / --disable-features value on
// its command line, and playwright appends caller args after its own switches,
// so any caller feature switch silently replaced playwright's whole list. every
// launch therefore emits one merged switch per name: playwright's defaults,
// the caller's features, and ours. assertGpuBrowserCommand reads the launched
// argv and fails loudly when the last switch drops a feature an earlier one
// named, so a playwright upgrade that adds a default cannot silently re-enable
// it here. keep these two lists equal to the installed playwright's chromiumSwitches
// (node_modules/playwright-core/lib/coreBundle.js, search disabledFeatures).
const PLAYWRIGHT_DISABLED_FEATURES = [
  'AimEnabled',
  'AvoidCorsURLLoaderRestartOnRedirect',
  'AvoidUnnecessaryBeforeUnloadCheckSync',
  'BlockOriginHeaderModificationOnRedirect',
  'BoundaryEventDispatchTracksNodeRemoval',
  'DestroyProfileOnBrowserClose',
  'DialMediaRouteProvider',
  'GlobalMediaControls',
  'HttpsUpgrades',
  'LensOverlay',
  'MediaRouter',
  'PaintHolding',
  'ThirdPartyStoragePartitioning',
  'Translate',
  'AutoDeElevate',
  'RenderDocument',
  'OptimizationHints',
  'NetworkTimeServiceQuerying',
  'msForceBrowserSignIn',
  'msEdgeUpdateLaunchServicesPreferredVersion',
]
const PLAYWRIGHT_ENABLED_FEATURES = ['CDPScreenshotNewSurface']
// chrome fetches network time from google right after startup and, when that
// response lands about half a second in, rebuilds every certificate verifier.
// the rebuild marks every http/2 and quic session as going away, and a request
// bound to one of those sessions at that instant fails with net::ERR_FAILED,
// which chrome never retries for a module script: a first navigation whose
// module graph spans that moment loses one random module and never mounts.
// --disable-background-networking does not cover the time fetch. an automation
// browser has no use for network time.
// a react-native-webview page whose framing refusal the sim lifts is a
// fulfilled response, which chrome files under the public address space, so
// local network access checks then block that page's navigation to any local
// origin, a hop no WKWebView ever refuses.
// a touch swipe from the left edge over a WebView belongs to the simulated app,
// not chromium's aura history-back navigation (which unloads the sim tab to about:blank).
const DISABLED_FEATURES = [
  'NetworkTimeServiceQuerying',
  'LocalNetworkAccessChecks',
  'OverscrollHistoryNavigation',
]

export function mergeFeatureSwitches(
  args: string[],
  platform: NodeJS.Platform,
  enabled: string[] = [],
): string[] {
  const enable = new Set([...PLAYWRIGHT_ENABLED_FEATURES, ...enabled])
  const disable = new Set([...PLAYWRIGHT_DISABLED_FEATURES, ...DISABLED_FEATURES])
  // chrome otherwise enumerates desktop and window thumbnails even for a WebView's own tab.
  if (platform === 'darwin' && args.includes('--auto-accept-this-tab-capture'))
    enable.add('UseSCContentSharingPicker')
  const rest: string[] = []
  for (const arg of args) {
    const match = /^--(enable|disable)-features=(.*)$/.exec(arg)
    if (!match) {
      rest.push(arg)
      continue
    }
    for (const feature of match[2].split(',')) {
      if (feature) (match[1] === 'enable' ? enable : disable).add(feature)
    }
  }
  for (const feature of enabled) disable.delete(feature)
  return [
    ...rest,
    `--enable-features=${[...enable].join(',')}`,
    `--disable-features=${[...disable].join(',')}`,
  ]
}

// Static Playwright configs cannot route their implicit browser launch through
// launchReapedChrome. Keep the exact GPU/fail-loud launch options here so those
// configs do not duplicate the unsafe-default stripping literal or drift from
// the explicit launcher policy.
export function gpuChromeLaunchOptions(
  opts: Record<string, unknown> = {},
  runtime: BrowserLaunchRuntime = currentRuntime(),
): Record<string, unknown> {
  opts = withHostHeadless(opts, runtime, false)
  const callerArgs = Array.isArray(opts.args) ? opts.args : []
  const unsafe = callerArgs.find(isSoftwareRendererArgument)
  if (unsafe !== undefined) {
    throw new Error(
      `[reap-browser] refused software-rendering Chrome launch argument ${String(unsafe)}`,
    )
  }
  if (opts.executablePath !== undefined) {
    throw new Error(
      '[reap-browser] executablePath bypasses Playwright Chrome for Testing and is not allowed',
    )
  }
  if (opts.ignoreDefaultArgs === true) {
    throw new Error(
      '[reap-browser] ignoreDefaultArgs=true bypasses required Chrome launch defaults',
    )
  }
  const managedGpuArgs = new Set([
    '--enable-unsafe-webgpu',
    '--enable-gpu',
    '--enable-gpu-rasterization',
    '--enable-zero-copy',
    '--ignore-gpu-blocklist',
  ])
  // full chrome on linux asks the user's systemd over the session bus to move
  // its main process into a transient app scope (user.slice, CPUWeight 100)
  // while its children stay in the caller's cgroup, which starves the main
  // process inside a protected compute scope. an unreachable session bus keeps
  // the whole tree where the caller put it. strip Dawn's Vulkan ICD overrides
  // so Chromium binds the system GPU driver instead of aborting WebGPU mapAsync.
  let env: unknown = opts.env
  let linuxVirtualX11Gpu = false
  if (runtime.platform === 'linux') {
    const linuxEnv: Record<string, unknown> = Object.assign(
      {},
      opts.env ?? runtime.env,
      LINUX_CHROME_SCOPE_ENV,
    )
    for (const key of LINUX_VULKAN_DRIVER_ENV) delete linuxEnv[key]
    if (!linuxEnv.DISPLAY) {
      if (runtime.env.DISPLAY) linuxEnv.DISPLAY = runtime.env.DISPLAY
      else if (runtime.virtualDisplay) linuxEnv.DISPLAY = runtime.virtualDisplay
    }
    // only force X11 headed mode on the dedicated virtual display (:199) so explicit
    // headless launches on an interactive Linux desktop never open a visible window.
    linuxVirtualX11Gpu = Boolean(
      runtime.virtualDisplay && linuxEnv.DISPLAY === runtime.virtualDisplay,
    )
    env = linuxEnv
  }
  const unmanagedCallerArgs = callerArgs.filter((arg) => {
    const value = String(arg)
    if (linuxVirtualX11Gpu && /^--headless(?:=.*)?$/i.test(value)) return false
    return !managedGpuArgs.has(value) && !value.startsWith('--use-angle=')
  })
  const callerArgSet = new Set(unmanagedCallerArgs.map(String))
  // compute unattended media flags before switching linux GPU launches to X11
  // headed mode so synthetic media devices stay active under virtual displays.
  const mediaArgs = unattendedMediaChromeArgs(opts, runtime).filter(
    (flag) => !callerArgSet.has(flag),
  )
  const callerIgnored = Array.isArray(opts.ignoreDefaultArgs)
    ? opts.ignoreDefaultArgs
    : []
  const ignoredDefaults = [
    ...new Set([...callerIgnored, '--disable-gpu', '--enable-unsafe-swiftshader']),
  ]
  return {
    ...opts,
    // ozone headless on linux drops webgpu offscreencanvas swapchains with zero-copy;
    // draw through the dedicated Xvfb display (:199) so presented frames reach screenshots.
    ...(linuxVirtualX11Gpu ? { headless: false } : {}),
    ...(env ? { env } : {}),
    // playwright's `chromium` channel is the full Google Chrome for Testing
    // app, not chromium_headless_shell. on macOS it has bundle id
    // com.google.chrome.for.testing, so automation cannot become the target of
    // Dock open/quit events intended for the user's com.google.Chrome browser.
    channel: 'chromium',
    args: mergeFeatureSwitches(
      [...unmanagedCallerArgs, ...mediaArgs, ...gpuChromeArgs(runtime.platform)],
      runtime.platform,
    ),
    ignoreDefaultArgs: ignoredDefaults,
  }
}

// playwright's own launch timeout is a wall-clock timer that keeps running
// while the load governor holds the browser, so the launch runs without it
// (`timeout: 0`) under a deadline that does not advance during a hold. on
// expiry the chrome this launch spawned is killed, which rejects the launch.
const DEFAULT_LAUNCH_TIMEOUT_MS = 180_000

export async function launchWithPauseAwareDeadline<B>(
  launch: (opts: Record<string, unknown>) => Promise<B>,
  opts: Record<string, unknown>,
): Promise<B> {
  const budget =
    typeof opts.timeout === 'number' ? opts.timeout : DEFAULT_LAUNCH_TIMEOUT_MS
  if (budget === 0) return launch(opts)
  // a unique switch marks this launch's own chrome, so a concurrent launch in
  // this process is never killed by this deadline
  const marker = `--peach-launch-id=${randomUUID()}`
  let expired = false
  // what the expiry sweep saw, so the timeout error reports it
  const cleanupAttempted: number[] = []
  const lookupFailed: number[] = []
  let sweepFailure: string | undefined
  const cancel = startLaunchDeadline(budget, () => {
    expired = true
    let children: number[] = []
    try {
      children = listProcessChildren([process.pid])
    } catch (err) {
      sweepFailure = err instanceof Error ? err.message : String(err)
    }
    for (const pid of children) {
      let marked: boolean
      try {
        marked = processCommand(pid).includes(marker)
      } catch {
        // already gone, or ps could not answer: ownership is unknown
        lookupFailed.push(pid)
        continue
      }
      if (!marked) continue
      cleanupAttempted.push(pid)
      killTree(pid)
    }
  })
  try {
    const args = Array.isArray(opts.args) ? opts.args : []
    return await launch({ ...opts, args: [...args, marker], timeout: 0 })
  } catch (err) {
    if (!expired) throw err
    const observed = [
      sweepFailure
        ? `child listing failed: ${sweepFailure}`
        : cleanupAttempted.length > 0
          ? `marked child pid(s) ${cleanupAttempted.join(', ')} observed, kill attempted (outcome not checked)`
          : lookupFailed.length > 0
            ? 'no marked child confirmed'
            : 'no marked child observed',
      lookupFailed.length > 0
        ? `command lookup failed for pid(s) ${lookupFailed.join(', ')}, ownership unknown`
        : undefined,
    ]
      .filter(Boolean)
      .join('; ')
    throw new Error(
      `[reap-browser] browser launch timed out after ${budget}ms; ${observed}`,
      { cause: err },
    )
  } finally {
    cancel()
  }
}

// build a launch thunk that requires GPU-backed Chrome for Testing (the
// `chromium` channel -> Metal) locally. this is Playwright's full browser app,
// with a different macOS identity from the user's Chrome. GitHub Actions Linux
// runners instead select Playwright's bundled chromium_headless_shell and its
// sanctioned SwiftShader renderer directly: a GPU-first launch is not viable
// on dedicated CPU-only runners and can succeed while exposing no WebGL2
// context. the shell's software-Skia path has no GPU and pegs every core
// (~2.4x cpu, the documented machine-freeze risk). any
// render-heavy local launcher wants this: sootsim's CanvasKit/WebGL canvas, and
// the factory headless-runtime-host that renders + screenshots a project's live
// app runtime. shared by both launchReapedChrome and
// launchReapedChromeScoped so platform selection lives in one place.
function platformChromeLaunch<B>(
  launch: (opts: Record<string, unknown>) => Promise<B>,
  opts: Record<string, unknown>,
  rendererTarget?: (browser: B) => Promise<unknown>,
  policy: BrowserLaunchPolicy = {},
): () => Promise<B> {
  return async () => {
    const runtime = policy.runtime ?? currentRuntime()
    const software = policy.software ?? softwareChromeAllowed(runtime)
    const options = software
      ? softwareChromeLaunchOptions(opts, runtime)
      : gpuChromeLaunchOptions(withClaimedSignalShutdown(opts), runtime)
    if (policy.provisionedExecutable)
      options.executablePath = policy.provisionedExecutable
    let browser: B
    try {
      browser = await launchWithPauseAwareDeadline(launch, options)
    } catch (err) {
      if (policy.provisionedExecutable || software) throw err
      const msg = err instanceof Error ? err.message : String(err)
      const missing =
        /not found at|not installed|Chromium distribution|Executable doesn't exist|No such file/i.test(
          msg,
        )
      if (!missing) throw err
      throw new Error(
        '[reap-browser] Playwright Chrome for Testing is required for local GPU browser work. Run `bun scripts/ops/install-playwright-browsers.ts chromium`.',
        { cause: err },
      )
    }
    if (software) return browser
    try {
      await validateLaunchedGpuBrowser(
        browser,
        runtime,
        rendererTarget,
        policy.processCommand,
        policy.processIdentity,
      )
    } catch (err) {
      await rejectLaunchedBrowser(browser)
      throw err
    }
    return browser
  }
}

// the GitHub Actions Linux implementation must not inherit a Chrome for
// Testing channel or executable override from its caller. select Playwright's
// bundled software Chromium and explicitly retain its sanctioned WebGL2-capable
// SwiftShader renderer instead.
export function softwareChromeLaunchOptions(
  opts: Record<string, unknown>,
  runtime: BrowserLaunchRuntime = currentRuntime(),
): Record<string, unknown> {
  opts = withHostHeadless(withClaimedSignalShutdown(opts), runtime, true)
  if (opts.ignoreDefaultArgs === true) {
    throw new Error(
      '[reap-browser] ignoreDefaultArgs=true bypasses required Chrome launch defaults',
    )
  }
  if (runtime.platform === 'linux') {
    // native dawn's driver selectors exclude chromium's bundled swiftshader.
    // isolate the browser child; keep the native host's loader and environment.
    const env: Record<string, unknown> = Object.assign(
      {},
      opts.env ?? runtime.env,
      LINUX_CHROME_SCOPE_ENV,
    )
    for (const key of LINUX_VULKAN_DRIVER_ENV) delete env[key]
    opts = { ...opts, env }
  }
  const callerArgs = Array.isArray(opts.args) ? opts.args.map(String) : []
  const callerArgSet = new Set(callerArgs)
  const mediaArgs = unattendedMediaChromeArgs(opts, runtime).filter(
    (flag) => !callerArgSet.has(flag),
  )
  if (
    runtime.platform === 'linux' &&
    (runtime.env.PEACH_NATIVE_COMPOSITOR === '1' ||
      ((runtime.env.PEACH_CONFORMANCE_SHELL ||
        runtime.env.CONFORMANCE_PROOF_DIR ||
        callerArgSet.has('--disable-gpu')) &&
        !runtime.env.PEACH_TEST_COMPOSITOR_BACKEND))
  ) {
    // managed proofs on cpu hosts raster directly in CanvasKit. forcing
    // Graphite over SwiftShader makes each readback wait on a software gpu.
    const native: Record<string, unknown> = {
      ...opts,
      // chrome 156's concurrent marker hits the filler-object check in
      // v8/src/heap/concurrent-marking.cc; native realms keep their own gc.
      // chromium keeps only the last --js-flags, so the caller's v8 flags join this one
      args: [
        ...callerArgs.filter((arg) => !arg.startsWith('--js-flags=')),
        ...mediaArgs,
        ...(callerArgSet.has('--disable-gpu') ? [] : ['--disable-gpu']),
        `--js-flags=${[
          ...callerArgs
            .filter((arg) => arg.startsWith('--js-flags='))
            .map((arg) => arg.slice('--js-flags='.length)),
          '--no-concurrent-marking',
        ].join(' ')}`,
        UNHINTED_TEXT,
      ],
    }
    delete native.channel
    delete native.executablePath
    return native
  }
  const unmanagedCallerArgs = callerArgs.filter((arg) => {
    return (
      !isSoftwareRendererArgument(arg) &&
      !/^--(?:use-angle|use-gl|use-vulkan|enable-unsafe-webgpu)(?:=|$)/i.test(arg) &&
      !/^--disable-(?:gpu-compositing|software-rasterizer|skia-graphite|vulkan|webgpu|gpu-watchdog)(?:=|$)/i.test(
        arg,
      ) &&
      !/^--enable-(?:gpu|gpu-rasterization|zero-copy|skia-graphite)(?:=|$)/i.test(arg) &&
      arg !== '--ignore-gpu-blocklist'
    )
  })
  const software: Record<string, unknown> = {
    ...opts,
    // software webgpu requires both the unsafe switch and Vulkan.
    args: mergeFeatureSwitches(
      [
        ...unmanagedCallerArgs,
        ...mediaArgs,
        '--use-angle=swiftshader',
        '--enable-unsafe-swiftshader',
        '--enable-unsafe-webgpu',
        // chromium's own compositor draws through SwiftShader's Vulkan too, which backs
        // webgpu canvases. with --enable-skia-graphite chromium 156 cannot start its gpu
        // process here: it exits three times and falls back to one without webgl or a
        // canvas backing, so a page has no webgpu or loses its device on the first frame.
        '--use-vulkan=swiftshader',
        // the GPU watchdog kills the GPU process when a task outlives its
        // timeout, and SwiftShader compiling or drawing on a CPU-limited
        // host can outlive it. the cost: a genuinely wedged GPU
        // process now holds its job until the job's own timeout instead of
        // dying fast.
        '--disable-gpu-watchdog',
        UNHINTED_TEXT,
      ],
      runtime.platform,
      ['Vulkan'],
    ),
  }
  delete software.channel
  delete software.executablePath
  return software
}

export function chromeLaunchOptions(
  opts: Record<string, unknown> = {},
  runtime: BrowserLaunchRuntime = currentRuntime(),
): Record<string, unknown> {
  opts = withClaimedSignalShutdown(opts)
  return softwareChromeAllowed(runtime)
    ? softwareChromeLaunchOptions(opts, runtime)
    : gpuChromeLaunchOptions(opts, runtime)
}

// prefer GPU-backed Chrome, reaped. pass the raw `chromium.launch` (or a
// `(o) => chromium.launchPersistentContext(dir, o)` closure) as `launch`.
export async function launchReapedChrome<B>(
  launch: (opts: Record<string, unknown>) => Promise<B>,
  opts: Record<string, unknown> = {},
  rendererTarget?: (browser: B) => Promise<unknown>,
  policy: BrowserLaunchPolicy = {},
): Promise<B> {
  return launchReaped(
    platformChromeLaunch(launch, opts, rendererTarget, policy),
    policy.processIdentity,
    policy.admission,
  )
}

// self-contained on purpose: the simulator's browser host runs this function's source.
export function shouldRetryUnsandboxed(
  errMessage: string,
  opts: {
    platform: string
    env: Record<string, string | undefined>
    exists: (path: string) => boolean
  },
): boolean {
  if (opts.platform !== 'linux') return false
  if (opts.env.PEACH_CHROMIUM_SANDBOX === '0' || opts.env.PEACH_CHROMIUM_SANDBOX === '1')
    return false
  // chrome has no sandbox at all for root, a container's usual account.
  if (!/No usable sandbox|Running as root without --no-sandbox/i.test(errMessage))
    return false
  // a container, a github-hosted runner vm or a claude cloud session's vm is thrown away after the job.
  // nobody sits at a machine without a display, so it counts as one.
  return (
    (!opts.env.DISPLAY && !opts.env.WAYLAND_DISPLAY) ||
    opts.exists('/.dockerenv') ||
    opts.exists('/run/.containerenv') ||
    Boolean(opts.env.container || opts.env.KUBERNETES_SERVICE_HOST) ||
    opts.env.RUNNER_ENVIRONMENT === 'github-hosted' ||
    opts.env.CLAUDE_CODE_REMOTE === 'true'
  )
}

// same GPU-Chrome preference as launchReapedChrome, but returns the scoped
// `reapNow()` for launchers with a mid-run teardown (relaunch/dispose) that must
// force-kill THIS launch's chrome tree on demand instead of only at process exit.
export async function launchReapedChromeScoped<B>(
  launch: (opts: Record<string, unknown>) => Promise<B>,
  opts: Record<string, unknown> = {},
  rendererTarget?: (browser: B) => Promise<unknown>,
  policy: BrowserLaunchPolicy = {},
): Promise<{ browser: B; reapNow: () => void }> {
  return launchReapedScoped(
    platformChromeLaunch(launch, opts, rendererTarget, policy),
    policy.processIdentity,
    policy.admission,
  )
}

// reap every tracked chrome tree NOW, on demand. for launchers with a mid-run
// teardown path (e.g. a force-kill in closeBrowsers()) that can't wait for the
// SIGTERM/exit handlers. idempotent — already-dead pids are no-ops — and only
// touches chromes THIS process spawned via launchReaped (a `chromium.launch()`
// not wrapped by launchReaped is untracked and never killed by this function).
export function reapSpawnedNow(): void {
  for (const tracked of reapPids.values()) killOwnedTree(tracked)
  reapPids.clear()
}
