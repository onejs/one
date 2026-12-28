import { access, mkdtemp, readFile, rm, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { startLinuxDisplay, waitForLinux } from './linuxDisplay'
import { command, record, waitForWindow, whenSettled } from './transport'
import type { OpenOptions } from '../../../one-v3/src/testing/types'
import type { NativeApp, NativeOptions, TestNode } from './transport'

function isTestNode(value: unknown): value is TestNode {
  return (
    record(value) &&
    (value.id === undefined || typeof value.id === 'string') &&
    typeof value.role === 'string' &&
    typeof value.name === 'string' &&
    typeof value.text === 'string' &&
    (value.content === undefined || typeof value.content === 'string') &&
    [value.x, value.y, value.width, value.height].every(
      (n) => typeof n === 'number' && Number.isFinite(n),
    )
  )
}

export function linuxTarget(config: NativeOptions) {
  if (process.platform !== 'linux')
    throw new Error('The Linux test target requires Linux')
  if (!config.app)
    throw new Error('The Linux test target requires --app <built launcher>')
  if (config.fps || config.device || config.scheme)
    throw new Error('The Linux test target accepts --app and --bundle-id')
  const executable = resolve(config.app)
  const id = config.bundleId ?? 'dev.one.LinuxTest'
  return async (options: OpenOptions): Promise<NativeApp> => {
    await access(executable)
    const root = await mkdtemp(join(tmpdir(), 'one-test-linux-'))
    const unix = join(root, 'test.sock')
    const log = join(root, 'app.log')
    try {
      const display = await startLinuxDisplay(root)
      try {
        await writeFile(log, '')
        const app = Bun.spawn([executable, id, 'One test'], {
          cwd: root,
          env: {
            ...display.env,
            ONE_LINUX_HEADLESS_SOCKET: unix,
            ONE_TEST_APPEARANCE: options.appearance,
            ONE_TEST_PATH: options.path,
          },
          stdout: Bun.file(log),
          stderr: Bun.file(log),
          windowsHide: true,
        })
        let closed = false
        const close = async () => {
          if (closed) return
          closed = true
          try {
            if (app.exitCode === null && app.signalCode === null)
              await command(
                'swaymsg',
                ['-q', '-s', display.socket, 'kill'],
                undefined,
                display.env,
                2500,
              )
          } finally {
            if (app.exitCode === null && app.signalCode === null) app.kill()
            await app.exited
            await display.close()
            await rm(root, { recursive: true, force: true })
          }
        }
        const request = async (path: string, body?: unknown) => {
          if (app.exitCode !== null || app.signalCode !== null)
            throw new Error(
              (await readFile(log, 'utf8')).trim() || 'The Linux app exited',
            )
          return fetch('http://localhost/' + path, {
            unix,
            signal: AbortSignal.timeout(3000),
            ...(body !== undefined && { method: 'POST', body: JSON.stringify(body) }),
          })
        }
        const snapshot = async () => {
          const response = await request('accessibility')
          if (!response.ok) throw new Error('Linux app accessibility is unavailable')
          const nodes: unknown = await response.json()
          if (!Array.isArray(nodes) || !nodes.every(isTestNode))
            throw new Error('Linux returned an invalid accessibility tree')
          return nodes
        }
        const input = async (path: string, node: TestNode, value?: string) => {
          const point = [node.x + node.width / 2, node.y + node.height / 2]
          const response = await request(
            path,
            value === undefined ? point : [...point, value],
          )
          if (!response.ok) throw new Error('Linux app rejected ' + path)
        }
        try {
          await waitForLinux('the first Graphite frame', async () => {
            if (app.exitCode !== null || app.signalCode !== null)
              throw new Error(
                (await readFile(log, 'utf8')).trim() || 'The Linux app exited',
              )
            const response = await request('ready').catch(() => undefined)
            if (response?.ok) return true
          })
          await waitForWindow(snapshot, executable)
        } catch (error) {
          const details = (await readFile(log, 'utf8')).trim()
          await close().catch(() => undefined)
          if (details) throw new Error(details, { cause: error })
          throw error
        }
        return {
          snapshot,
          settle: (timeoutMs) =>
            whenSettled(async () => (await request('unsettled')).text(), timeoutMs),
          tap: (node) => input('tap', node),
          async screenshot(file) {
            await command('grim', ['-t', 'png', file], undefined, display.env)
          },
          fill: (node, value) => input('fill', node, value),
          close,
        }
      } catch (error) {
        await display.close()
        throw error
      }
    } catch (error) {
      await rm(root, { recursive: true, force: true })
      throw error
    }
  }
}
