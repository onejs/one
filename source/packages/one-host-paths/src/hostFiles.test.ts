import { expect, test } from 'bun:test'
import { lstatSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import {
  fileLinkKind,
  heldRemoveCodes,
  heldRenameCodes,
  linkFile,
  retrying,
  retryingSync,
} from './hostFiles'

const failure = (code: string) => Object.assign(new Error(code), { code })

// an operation that fails with each given error in turn, then returns `done`
function failing(errors: readonly Error[]) {
  const calls = { count: 0 }
  const operation = () => {
    const error = errors[calls.count++]
    if (error) throw error
    return 'done'
  }
  return { calls, operation }
}

test('a delete Windows refuses while a file is held open is tried again after a growing wait', () => {
  const { calls, operation } = failing([
    failure('EBUSY'),
    failure('EPERM'),
    failure('ENOTEMPTY'),
  ])
  const waits: number[] = []
  expect(
    retryingSync(operation, (milliseconds) => waits.push(milliseconds), heldRemoveCodes),
  ).toBe('done')
  expect(calls.count).toBe(4)
  expect(waits).toEqual([100, 200, 300])
})

test('each code a held file or an exhausted handle table gives a delete is retried, any other fails at once', () => {
  for (const code of ['EBUSY', 'EPERM', 'ENOTEMPTY', 'EMFILE', 'ENFILE']) {
    const { operation } = failing([failure(code)])
    expect(retryingSync(operation, () => {}, heldRemoveCodes)).toBe('done')
  }
  const { calls, operation } = failing([failure('ENOENT')])
  expect(() => retryingSync(operation, () => {}, heldRemoveCodes)).toThrow('ENOENT')
  expect(calls.count).toBe(1)
})

test('a rename over an open target is retried, a rename onto a folder that holds files fails at once', () => {
  for (const code of ['EBUSY', 'EPERM', 'EACCES']) {
    const { operation } = failing([failure(code)])
    expect(retryingSync(operation, () => {}, heldRenameCodes)).toBe('done')
  }
  for (const code of ['ENOTEMPTY', 'EEXIST']) {
    const { calls, operation } = failing([failure(code)])
    const waits: number[] = []
    expect(() =>
      retryingSync(
        operation,
        (milliseconds) => waits.push(milliseconds),
        heldRenameCodes,
      ),
    ).toThrow(code)
    expect(calls.count).toBe(1)
    expect(waits).toEqual([])
  }
})

test('a file still held after the last try fails with its own error', () => {
  const { calls, operation } = failing(Array.from({ length: 5 }, () => failure('EBUSY')))
  const waits: number[] = []
  expect(() =>
    retryingSync(operation, (milliseconds) => waits.push(milliseconds), heldRemoveCodes, {
      attempts: 3,
      delay: 10,
    }),
  ).toThrow('EBUSY')
  expect(calls.count).toBe(4)
  expect(waits).toEqual([10, 20, 30])
})

test('the asynchronous form waits and retries as the synchronous one does', async () => {
  const { calls, operation } = failing([failure('EPERM'), failure('EBUSY')])
  const waits: number[] = []
  expect(
    await retrying(
      async () => operation(),
      async (milliseconds) => {
        waits.push(milliseconds)
      },
      heldRemoveCodes,
    ),
  ).toBe('done')
  expect(calls.count).toBe(3)
  expect(waits).toEqual([100, 200])
  const refused = failing([failure('ENOTEMPTY')])
  await expect(
    retrying(
      async () => refused.operation(),
      async () => {},
      heldRenameCodes,
    ),
  ).rejects.toThrow('ENOTEMPTY')
  expect(refused.calls.count).toBe(1)
})

test('a file is linked on POSIX and copied on Windows, where a symlink needs privilege', () => {
  expect(fileLinkKind('win32')).toBe('copy')
  expect(fileLinkKind('linux')).toBe('symlink')
  expect(fileLinkKind('darwin')).toBe('symlink')
  const folder = mkdtempSync(join(tmpdir(), 'one-host-files-'))
  try {
    const source = join(folder, 'Source.kt')
    writeFileSync(source, 'class Source\n')
    linkFile(source, join(folder, 'Copied.kt'), 'win32')
    expect(lstatSync(join(folder, 'Copied.kt')).isSymbolicLink()).toBe(false)
    expect(readFileSync(join(folder, 'Copied.kt'), 'utf8')).toBe('class Source\n')
  } finally {
    rmSync(folder, { recursive: true, force: true })
  }
})
