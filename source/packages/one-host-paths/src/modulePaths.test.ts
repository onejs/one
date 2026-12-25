import { expect, test } from 'bun:test'
import { posix } from 'node:path'
import { pathFunctions } from './modulePaths'

const windows = pathFunctions('win32')
const linux = pathFunctions('linux')

test('a path made on Windows has `/` between its folders and keeps its volume', () => {
  expect(windows.join('C:\\app', 'src', 'page.tsx')).toBe('C:/app/src/page.tsx')
  expect(windows.resolve('C:/app/src', '../routes/index.tsx')).toBe(
    'C:/app/routes/index.tsx',
  )
  expect(windows.relative('C:\\app', 'C:/app/src/page.tsx')).toBe('src/page.tsx')
  expect(windows.relative('C:/app/src', 'C:/app/public')).toBe('../public')
  expect(windows.relative('C:/app', 'D:\\kit\\index.ts')).toBe('D:/kit/index.ts')
})

test('a host path turns into a module path and back', () => {
  for (const [host, module] of [
    ['C:\\app\\src\\page.tsx', 'C:/app/src/page.tsx'],
    ['\\\\server\\share\\page.tsx', '//server/share/page.tsx'],
  ] as const) {
    expect(windows.modulePath(host)).toBe(module)
    expect(windows.moduleId(host)).toBe(module)
    expect(windows.moduleId(module)).toBe(module)
    expect(windows.hostPath(module)).toBe(host)
    expect(windows.hostPath(host)).toBe(host)
  }
  expect(windows.modulePath('guides\\routing.md')).toBe('guides/routing.md')
})

test('a name that is no Windows path stays as it is', () => {
  for (const name of [
    'react',
    './page',
    '/logo.png?url',
    'node:path',
    'data:text/plain,a\\b',
    'one-virtual:entry',
    'one-raw:C:/app/a.txt',
  ]) {
    expect(windows.moduleId(name)).toBe(name)
    expect(windows.hostPath(name)).toBe(name)
  }
})

test('off Windows a path is what node makes of it, a `\\` in a name included', () => {
  expect(linux.join).toBe(posix.join)
  expect(linux.resolve).toBe(posix.resolve)
  expect(linux.relative).toBe(posix.relative)
  for (const change of [linux.modulePath, linux.moduleId, linux.hostPath])
    for (const path of ['/app/a\\b.ts', 'C:\\app', 'C:/app'])
      expect(change(path)).toBe(path)
})

test('the functions take a list’s items as they come', () => {
  expect(['C:\\a', 'C:\\b'].map(windows.modulePath)).toEqual(['C:/a', 'C:/b'])
})
