import { afterEach, beforeEach, expect, test } from 'bun:test'
import { mkdtempSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { removeRetryingSync } from '@one/bundler/host-files'
import {
  holdKernelLockSync,
  lockHolder,
  tryHoldKernelLockSync,
  tryWithKernelLock,
  withKernelLock,
  withSharedKernelLock,
} from './kernel-lock'

let directory: string
beforeEach(() => {
  directory = mkdtempSync(join(tmpdir(), 'kernel-lock-'))
})
afterEach(() => {
  removeRetryingSync(directory, { recursive: true, force: true })
})

test('Windows holds a lock with a program it ships, every other host with perl', () => {
  expect(lockHolder('C:\\locks\\state.lock', 'wait', 'win32').command).toBe(
    'powershell.exe',
  )
  expect(lockHolder('/locks/state.lock', 'wait', 'linux').command).toBe('perl')
  expect(lockHolder('/locks/state.lock', 'try', 'darwin').command).toBe('perl')
})

test('an exclusive lock keeps every other holder out until it ends, on this host', async () => {
  const file = join(directory, 'state.lock')
  const inside = await withKernelLock(file, () =>
    tryWithKernelLock(file, () => 'second holder'),
  )
  expect(inside).toBeNull()
  expect(await tryWithKernelLock(file, () => 'after')).toEqual({ value: 'after' })
  expect(await withKernelLock(file, () => 'again')).toBe('again')
}, 30_000)

test('shared holders hold the lock together and keep an exclusive one out, on this host', async () => {
  const file = join(directory, 'state.lock')
  const inside = await withSharedKernelLock(file, () =>
    withSharedKernelLock(file, () => tryWithKernelLock(file, () => 'exclusive')),
  )
  expect(inside).toBeNull()
}, 30_000)

test('the synchronous holder answers busy while another holds the lock, on this host', () => {
  const file = join(directory, 'state.lock')
  const release = holdKernelLockSync(file, 20_000)
  try {
    expect(tryHoldKernelLockSync(file)).toBeUndefined()
  } finally {
    release()
  }
  holdKernelLockSync(file, 20_000)()
}, 30_000)
