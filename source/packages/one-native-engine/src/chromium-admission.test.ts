import { afterEach, expect, test } from 'bun:test'
import * as childProcess from 'node:child_process'
import * as fs from 'node:fs'
import * as os from 'node:os'
import * as path from 'node:path'
import { readChromiumQueue } from './chromium-admission'

const cleanups: (() => void)[] = []
afterEach(() => {
  for (const cleanup of cleanups.splice(0)) cleanup()
})

// a ticket names its pid and the second that process started; a pid started after that
// second is another process, so its ticket is stale
test("a ticket is checked against its process's start on every host", () => {
  // bun test reads dates in UTC, and ps prints them in its environment's zone
  const zone = process.env.TZ
  process.env.TZ = 'UTC'
  const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'one-chromium-queue-'))
  const idle = ['-e', 'setInterval(() => {}, 1000)']
  const child = childProcess.spawn(process.execPath, idle, {
    stdio: 'ignore',
    windowsHide: true,
  })
  const deps = { fs, os: { ...os, tmpdir: () => scratch }, path, childProcess }
  const started = Math.floor(Date.now() / 1000)
  const live = `${child.pid}-${started}-live`
  const reused = `${child.pid}-0-reused`
  const { dir } = readChromiumQueue(deps, new Map())
  cleanups.push(() => {
    if (zone === undefined) delete process.env.TZ
    else process.env.TZ = zone
    child.kill('SIGKILL')
    for (const name of [live, reused]) fs.rmSync(path.join(dir, name), { force: true })
    fs.rmSync(scratch, { recursive: true, force: true })
  })
  for (const name of [live, reused]) fs.closeSync(fs.openSync(path.join(dir, name), 'wx'))
  const verified = new Map<string, boolean>()
  const { tickets } = readChromiumQueue(deps, verified)
  expect(verified.get(live)).toBe(true)
  expect(verified.get(reused)).toBe(false)
  expect(tickets).toContain(live)
  expect(tickets).not.toContain(reused)
}, 60_000)
