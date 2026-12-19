import { expect, test } from 'bun:test'
import { spawn } from 'node:child_process'
import { killTree, processIdentity } from './reap-browser'

const alive = (pid: number) => {
  try {
    process.kill(pid, 0)
    return true
  } catch (error) {
    return (error as NodeJS.ErrnoException).code === 'EPERM'
  }
}

async function ends(pid: number, deadline: number) {
  while (alive(pid)) {
    if (Date.now() > deadline) return false
    await Bun.sleep(20)
  }
  return true
}

const idle = ['-e', 'setInterval(() => {}, 1000)']

test('a process reads one identity while it lives and none once it has ended', async () => {
  const child = spawn(process.execPath, idle, { stdio: 'ignore', windowsHide: true })
  const exited = new Promise<void>((resolveExit) =>
    child.once('exit', () => resolveExit()),
  )
  const pid = child.pid!
  try {
    const identity = processIdentity(pid)
    expect(identity).not.toBeNull()
    expect(processIdentity(pid)).toBe(identity)
  } finally {
    child.kill('SIGKILL')
  }
  await exited
  expect(processIdentity(pid)).toBeNull()
}, 60_000)

// on Windows the started process leaves Bun's job, so only ending the whole tree ends it
const startsAnother = [
  "const started = require('node:child_process').spawn(process.execPath, ['-e', 'setInterval(() => {}, 1000)'], { stdio: 'ignore', windowsHide: true, detached: process.platform === 'win32' })",
  'console.log(started.pid)',
  'setInterval(() => {}, 1000)',
].join('\n')

test('a killed tree ends whole, the process its root started included', async () => {
  const root = spawn(process.execPath, ['-e', startsAnother], {
    stdio: ['ignore', 'pipe', 'ignore'],
    windowsHide: true,
  })
  const started = await new Promise<number>((resolvePid) => {
    let text = ''
    root.stdout!.on('data', (chunk: Buffer) => {
      text += chunk
      const line = /^(\d+)\r?\n/.exec(text)
      if (line) resolvePid(Number(line[1]))
    })
  })
  try {
    killTree(root.pid!)
    expect(await ends(root.pid!, Date.now() + 5_000)).toBe(true)
    expect(await ends(started, Date.now() + 5_000)).toBe(true)
  } finally {
    if (alive(started)) process.kill(started, 'SIGKILL')
    if (alive(root.pid!)) process.kill(root.pid!, 'SIGKILL')
  }
}, 60_000)
