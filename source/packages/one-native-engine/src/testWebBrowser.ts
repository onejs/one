import { existsSync } from 'node:fs'
import { mkdtemp } from 'node:fs/promises'
import { homedir, tmpdir } from 'node:os'
import { join } from 'node:path'
import { setTimeout as sleep } from 'node:timers/promises'
import { bunExecutable, bunEnvironment } from '@one/bundler/bun-process'
import { removeRetrying } from '@one/bundler/host-files'
import { CdpWs } from './cdp-ws'
import {
  installPinnedPlaywrightCore,
  PINNED_PLAYWRIGHT_CORE,
} from './playwright-core-pin'
import {
  launchReapedScoped,
  LINUX_CHROME_SCOPE_ENV,
  UNATTENDED_MEDIA_CHROME_ARGS,
} from './reap-browser'
import { withRuntimeInstallLock } from './verifiedDownload'

function findWebBrowser() {
  for (const name of [
    'google-chrome',
    'google-chrome-stable',
    'chromium',
    'chromium-browser',
  ]) {
    const executable = Bun.which(name)
    if (executable) return executable
  }
  if (process.platform !== 'darwin') return
  for (const applications of ['/Applications', join(homedir(), 'Applications')]) {
    for (const name of ['Google Chrome', 'Chromium', 'Google Chrome for Testing']) {
      const executable = Bun.which(
        join(applications, name + '.app', 'Contents/MacOS', name),
      )
      if (executable && existsSync(executable)) return executable
    }
  }
}

export async function resolveWebBrowser() {
  const localBrowser = findWebBrowser()
  if (localBrowser) return localBrowser
  const cache = join(
    process.env.ONE_HOME ?? join(homedir(), '.one'),
    'browser',
    PINNED_PLAYWRIGHT_CORE.version,
  )
  return withRuntimeInstallLock(cache, async () => {
    const installer = join(cache, 'installer')
    if (!existsSync(join(installer, 'package.json'))) {
      await installPinnedPlaywrightCore(installer, 'https://registry.npmjs.org')
    }
    const env = {
      ...bunEnvironment(
        Object.fromEntries(
          Object.entries(process.env).filter(([name]) => !name.startsWith('PLAYWRIGHT_')),
        ),
      ),
      PLAYWRIGHT_BROWSERS_PATH: join(cache, 'chromium'),
    }
    async function run(args: string[], failure: string) {
      const child = Bun.spawn([bunExecutable, '--no-env-file', ...args], {
        cwd: installer,
        env,
        stdout: 'pipe',
        stderr: 'pipe',
        windowsHide: true,
      })
      const [code, stdout, stderr] = await Promise.all([
        child.exited,
        new Response(child.stdout).text(),
        new Response(child.stderr).text(),
      ])
      if (code !== 0) throw new Error(failure, { cause: stderr.trim() })
      return stdout.trim()
    }
    const probe = `const {chromium} = require('./index.js'); console.log(chromium.executablePath());`
    const executable = await run(['--eval', probe], 'Could not locate Chromium')
    if (executable && existsSync(executable)) return executable
    if (!executable) throw new Error('Chromium is unavailable on this platform')
    console.error(`Downloading Chromium for web tests and audits to ${cache}`)
    await run(
      [join(installer, 'cli.js'), 'install', 'chromium', '--no-shell', '--no-progress'],
      'Could not download Chromium',
    )
    if (!existsSync(executable)) throw new Error('Chromium installation did not complete')
    return executable
  })
}

export async function waitFor<T>(
  read: () => T | Promise<T>,
  timeout: number,
  error: string,
) {
  const deadline = performance.now() + timeout
  while (true) {
    const value = await read()
    if (value) return value
    if (performance.now() >= deadline) throw new Error(error)
    await sleep(25)
  }
}

export type WebSession = {
  send<Result = unknown>(method: string, params?: unknown): Promise<Result>
  on<Params>(method: string, listener: (event: Params) => void): void
}

export async function launchWebBrowser(executable: string) {
  const profile = await mkdtemp(join(tmpdir(), 'one-web-browser-'))
  let socket: CdpWs | undefined
  let stop: (() => Promise<void>) | undefined
  async function close() {
    socket?.close()
    try {
      await stop?.()
    } finally {
      await removeRetrying(profile, { force: true, recursive: true })
    }
  }
  try {
    const { browser, reapNow } = await launchReapedScoped(async () => {
      const child = Bun.spawn(
        [
          executable,
          '--headless',
          '--no-first-run',
          '--no-default-browser-check',
          '--disable-background-networking',
          // each page is its own window, and macos chrome stops frames in a covered one
          '--disable-backgrounding-occluded-windows',
          '--password-store=basic',
          '--use-mock-keychain',
          '--mute-audio',
          // an elevated windows chrome otherwise relaunches itself and its first process exits
          '--do-not-de-elevate',
          ...UNATTENDED_MEDIA_CHROME_ARGS,
          '--remote-debugging-address=127.0.0.1',
          '--remote-debugging-port=0',
          '--user-data-dir=' + profile,
          'about:blank',
        ],
        {
          env:
            process.platform === 'linux'
              ? { ...process.env, ...LINUX_CHROME_SCOPE_ENV }
              : process.env,
          stdout: 'ignore',
          stderr: 'ignore',
          windowsHide: true,
        },
      )
      return { process: () => child }
    })
    const child = browser.process()
    stop = async () => {
      reapNow()
      if (child.exitCode === null) child.kill('SIGKILL')
      await child.exited
    }
    const endpoint = join(profile, 'DevToolsActivePort')
    const address = await waitFor(
      async () => {
        if (child.exitCode !== null)
          throw new Error(`Chrome exited with status ${child.exitCode}`)
        const endpointFile = Bun.file(endpoint)
        if (!(await endpointFile.exists())) return
        const [port, path] = (await endpointFile.text()).trim().split('\n')
        if (/^[0-9]+$/.test(port) && path?.startsWith('/devtools/browser/'))
          return `ws://127.0.0.1:${port}${path}`
      },
      10_000,
      'Chrome did not open its DevTools endpoint',
    )
    const connection = new CdpWs(address)
    socket = connection
    await connection.open()
    return {
      async newPage() {
        const { browserContextId } = await connection.send<{ browserContextId: string }>(
          'Target.createBrowserContext',
          { disposeOnDetach: true },
        )
        const removeListeners: (() => void)[] = []
        const close = async () => {
          for (const remove of removeListeners) remove()
          await connection.send('Target.disposeBrowserContext', { browserContextId })
        }
        try {
          const { targetId } = await connection.send<{ targetId: string }>(
            'Target.createTarget',
            { url: 'about:blank', browserContextId },
          )
          const { sessionId } = await connection.send<{ sessionId: string }>(
            'Target.attachToTarget',
            { targetId, flatten: true },
          )
          return {
            send: <Result = unknown>(method: string, params?: unknown) =>
              connection.send<Result>(method, params, 30_000, sessionId),
            on<Params>(method: string, listener: (event: Params) => void) {
              const receive = (event: Params, owner?: string) => {
                if (owner === sessionId) listener(event)
              }
              connection.on(method, receive)
              removeListeners.push(() => connection.off(method, receive))
            },
            close,
          }
        } catch (error) {
          await close()
          throw error
        }
      },
      close,
    }
  } catch (error) {
    await close()
    throw error
  }
}
