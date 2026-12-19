import { expect, test } from 'bun:test'
import { spawn } from 'node:child_process'
import { listProcessChildren, terminateProcessTree } from './process-group'

test('a process lists the children it started', async () => {
  const child = spawn(process.execPath, ['-e', 'setInterval(() => {}, 1000)'], {
    stdio: 'ignore',
    windowsHide: true,
  })
  const exited = new Promise<void>((resolveExit) =>
    child.once('exit', () => resolveExit()),
  )
  try {
    expect(listProcessChildren([process.pid])).toContain(child.pid!)
  } finally {
    child.kill('SIGKILL')
    await exited
  }
}, 60_000)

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

// on Windows Bun ends the children it started with it, as they share its job: this child leaves the
// job, so only ending the whole tree ends it, as with a program that is not Bun
const startsAnother = [
  "const started = require('node:child_process').spawn(process.execPath, ['-e', 'setInterval(() => {}, 1000)'], { stdio: 'ignore', windowsHide: true, detached: process.platform === 'win32' })",
  'console.log(started.pid)',
  'setInterval(() => {}, 1000)',
].join('\n')

test('a process tree ends whole, the process its root started included', async () => {
  // as verifiedDownload starts its extractor: a process group of its own on POSIX
  const root = spawn(process.execPath, ['-e', startsAnother], {
    stdio: ['ignore', 'pipe', 'ignore'],
    detached: process.platform !== 'win32',
    windowsHide: true,
  })
  const exited = new Promise<void>((resolveExit) =>
    root.once('exit', () => resolveExit()),
  )
  const started = await new Promise<number>((resolvePid) => {
    let text = ''
    root.stdout!.on('data', (chunk: Buffer) => {
      text += chunk
      const line = /^(\d+)\r?\n/.exec(text)
      if (line) resolvePid(Number(line[1]))
    })
  })
  try {
    await terminateProcessTree(root)
    await exited
    expect(await ends(started, Date.now() + 5_000)).toBe(true)
  } finally {
    if (alive(started)) process.kill(started, 'SIGKILL')
  }
  // taskkill walks every process on the machine: seconds, and more under load
}, 60_000)
