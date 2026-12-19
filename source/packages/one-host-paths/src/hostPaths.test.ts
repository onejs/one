import { expect, test } from 'bun:test'
import {
  bunEmbeddedRoot,
  installedPackageRoot,
  isBunEmbedded,
  leavesFolder,
  posixSeparators,
} from './hostPaths'

test('a Windows path reads with `/` between its folders, a POSIX path as it is', () => {
  expect(posixSeparators('C:\\app\\node_modules\\react-native\\index.js')).toBe(
    'C:/app/node_modules/react-native/index.js',
  )
  expect(posixSeparators('/app/node_modules/react-native/index.js')).toBe(
    '/app/node_modules/react-native/index.js',
  )
})

test('a module’s installed package is found from a Windows path as from a POSIX one', () => {
  expect(installedPackageRoot('/app/node_modules/@scope/kit/lib/index.js')).toBe(
    '/app/node_modules/@scope/kit',
  )
  expect(installedPackageRoot('C:\\app\\node_modules\\@scope\\kit\\lib\\index.js')).toBe(
    'C:/app/node_modules/@scope/kit',
  )
  expect(
    installedPackageRoot(
      'C:\\app\\node_modules\\react-native-nitro-image\\src\\index.ts',
    ),
  ).toBe('C:/app/node_modules/react-native-nitro-image')
  expect(installedPackageRoot('C:\\app\\src\\App.tsx')).toBeUndefined()
})

test('a file embedded in a Bun executable is told from a file on disk on Windows as on POSIX', () => {
  expect(isBunEmbedded('B:/~BUN/root/one.exe')).toBe(true)
  expect(isBunEmbedded('B:\\~BUN\\root\\package\\dist-lib\\cli.js')).toBe(true)
  expect(isBunEmbedded('/$bunfs/root/one')).toBe(true)
  expect(isBunEmbedded('C:\\app\\node_modules\\one\\dist-lib\\cli.js')).toBe(false)
  expect(isBunEmbedded('/app/node_modules/one/dist-lib/cli.js')).toBe(false)
})

test("the embedded root is the one the executable's target platform serves", () => {
  expect(bunEmbeddedRoot('win32')).toBe('B:/~BUN/root/')
  expect(bunEmbeddedRoot('linux')).toBe('/$bunfs/root/')
  expect(bunEmbeddedRoot('darwin')).toBe('/$bunfs/root/')
})

test('a relative path leaves its folder when it climbs out of it or names another drive', () => {
  for (const path of [
    '..',
    '../a',
    '..\\a',
    'D:/a',
    'D:\\a',
    '/a',
    '\\\\server\\share\\a',
  ])
    expect(leavesFolder(path)).toBe(true)
  for (const path of ['', 'a', 'a/b', '..a', 'a/..b', 'a\\b'])
    expect(leavesFolder(path)).toBe(false)
})
