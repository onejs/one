import { afterEach, expect, test } from 'bun:test'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { storeLockOwner, storeLockOwnerLives, takeStoreLock } from './store-lock'

const directories: string[] = []
afterEach(() => {
  for (const directory of directories.splice(0))
    rmSync(directory, { recursive: true, force: true })
})

function scratch() {
  const directory = mkdtempSync(join(tmpdir(), 'one-store-lock-'))
  directories.push(directory)
  return directory
}

test('a lock no build holds names no owner', () => {
  expect(storeLockOwner(join(scratch(), 'module.lock'))).toBe('')
})

test('the first claim takes the lock and the next finds it held by the first', () => {
  const directory = scratch()
  const lock = join(directory, 'module.lock')
  const first = join(directory, 'module.lock.100')
  const second = join(directory, 'module.lock.200')
  writeFileSync(first, '100')
  writeFileSync(second, '200')
  expect(takeStoreLock(first, lock)).toBe(true)
  expect(takeStoreLock(second, lock)).toBe(false)
  expect(storeLockOwner(lock)).toBe('100')
})

test('a lock names a live owner until its process exits', async () => {
  expect(storeLockOwnerLives(String(process.pid))).toBe(true)
  const child = Bun.spawn([process.execPath, '-e', ''], { windowsHide: true })
  await child.exited
  expect(storeLockOwnerLives(String(child.pid))).toBe(false)
}, 60_000)

test('a lock that names no pid has no live owner', () => {
  expect(storeLockOwnerLives('')).toBe(false)
  expect(storeLockOwnerLives('not-a-pid')).toBe(false)
})
