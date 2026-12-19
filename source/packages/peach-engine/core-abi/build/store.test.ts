import { afterEach, expect, test } from 'bun:test'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { dependencyPaths, relocateStoredItem } from './store'

const folders: string[] = []
afterEach(() => {
  for (const folder of folders.splice(0)) rmSync(folder, { recursive: true, force: true })
})

function dependencyFile(text: string) {
  const folder = mkdtempSync(join(tmpdir(), 'peach-store-'))
  folders.push(folder)
  const file = join(folder, 'object.o.d')
  writeFileSync(file, text)
  return file
}

test('a Windows compiler’s dependency file names each path in its `/` form', () => {
  const file = dependencyFile(
    'C:\\out\\core\\layout.o: C:\\repo\\native\\core\\layout.cpp \\\r\n' +
      '  C:\\repo\\native\\core\\node\\ style.h C:/Program\\ Files/LLVM/lib/clang/19/include/stddef.h\r\n',
  )
  expect(dependencyPaths(file)).toEqual([
    'C:/repo/native/core/layout.cpp',
    'C:/repo/native/core/node style.h',
    'C:/Program Files/LLVM/lib/clang/19/include/stddef.h',
  ])
})

test('a POSIX compiler’s dependency file reads as it is written', () => {
  const file = dependencyFile(
    '/out/core/layout.o: /repo/native/core/layout.cpp \\\n /repo/native/a\\ b.h /repo/native/c\\#d.h\n',
  )
  expect(dependencyPaths(file)).toEqual([
    '/repo/native/core/layout.cpp',
    '/repo/native/a b.h',
    '/repo/native/c#d.h',
  ])
})

test('a stored item below an earlier store moves below this one on Windows as on POSIX', () => {
  const windows = 'D:\\builders\\cache\\peach-modules\\core-ios-1a2b'
  expect(
    relocateStoredItem(
      'C:\\old\\peach-modules\\core-ios-1a2b\\objects\\layout.o',
      windows,
    ),
  ).toBe(windows + '/objects/layout.o')
  expect(
    relocateStoredItem('-IC:\\old\\peach-modules\\core-ios-1a2b\\include', windows),
  ).toBe('-I' + windows + '/include')
  expect(relocateStoredItem('C:\\old\\peach-modules\\core-ios-1a2b', windows)).toBe(
    windows,
  )
  const posixStore = '/home/dev/builders/cache/peach-modules/core-ios-1a2b'
  expect(
    relocateStoredItem(
      '/Users/dev/builders/peach-modules/core-ios-1a2b/objects/layout.o',
      posixStore,
    ),
  ).toBe(posixStore + '/objects/layout.o')
  expect(relocateStoredItem('-I/old/core-ios-1a2b/include', posixStore)).toBe(
    '-I' + posixStore + '/include',
  )
})

test('an item already below this store, or below no store, stays as it is', () => {
  const windows = 'D:\\builders\\cache\\peach-modules\\core-ios-1a2b'
  for (const item of [
    windows + '\\objects\\layout.o',
    windows + '/objects/layout.o',
    'C:\\sdk\\include\\stdio.h',
    'objects/layout.o',
    '-DPEACH_GUEST',
  ])
    expect(relocateStoredItem(item, windows)).toBe(item)
})
