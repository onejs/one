import { createInterface } from 'node:readline'
import { Readable } from 'node:stream'
import { xcodeUiEnv } from '../xcodeUiEnv'
import { record } from './transport'
import type { TouchSample } from '../../../one-v3/src/testing/types'

export async function iosTestInput(axe: string, device: string) {
  const child = Bun.spawn([axe, 'one-test-input', '--udid', device], {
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
      if (line.done)
        throw new Error(
          'The iOS test input session exited. Use the AXe build with One test input.',
        )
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
