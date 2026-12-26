import { homedir } from 'node:os'
import { join } from 'node:path'
import { createInterface } from 'node:readline'
import { Readable } from 'node:stream'
import { installVerifiedTarball, nativeReleaseOrigin } from '../verifiedDownload'
import { xcodeUiEnv } from '../xcodeUiEnv'
import { record } from './transport'
import type { TouchSample } from '../../../one-v3/src/testing/types'

// One's AXe archive from scripts/build-one-axe.ts, the only AXe with one-test-input
const oneAxe = 'c63e1eabd6bcb435981556635173707d6adb4a2c0da173b1c52926984948623b'

export async function iosTestInput(device: string) {
  const directory = join(process.env.ONE_HOME ?? join(homedir(), '.one'), 'axe', oneAxe)
  await installVerifiedTarball({
    url: `${nativeReleaseOrigin()}/archives/${oneAxe}.tgz`,
    digest: { algorithm: 'sha256', encoding: 'hex', value: oneAxe },
    destDir: directory,
    installedMarker: 'axe',
    label: "One's AXe",
  })
  const child = Bun.spawn([join(directory, 'axe'), 'one-test-input', '--udid', device], {
    stdin: 'pipe',
    stdout: 'pipe',
    stderr: 'inherit',
    env: xcodeUiEnv(),
    windowsHide: true,
  })
  const output = createInterface({ input: Readable.from(child.stdout) })
  const lines = output[Symbol.asyncIterator]()
  let closed = false
  async function close(force = false) {
    if (closed) return
    closed = true
    output.close()
    if (force) child.kill()
    await child.stdin.end()
    await child.exited
  }
  async function read() {
    let timer: ReturnType<typeof setTimeout> | undefined
    try {
      const line = await Promise.race([
        lines.next(),
        new Promise<never>((_, reject) => {
          timer = setTimeout(() => {
            reject(new Error('The simulator input connection stopped responding'))
          }, 30_000)
        }),
      ])
      if (line.done) throw new Error('The iOS test input session exited')
      const reply: unknown = JSON.parse(line.value)
      if (!record(reply)) throw new Error('Invalid iOS test input response')
      if (typeof reply.error === 'string') throw new Error(reply.error)
      return reply
    } finally {
      clearTimeout(timer)
    }
  }
  try {
    if ((await read()).ready !== true) throw new Error('iOS test input did not start')
  } catch (error) {
    await close(true)
    throw error
  }
  return {
    async touch(steps: readonly TouchSample[]) {
      try {
        child.stdin.write(JSON.stringify(steps) + '\n')
        await child.stdin.flush()
        if ((await read()).ok !== true)
          throw new Error('iOS test input did not acknowledge touch')
      } catch (error) {
        await close(true)
        throw error
      }
    },
    close,
  }
}
