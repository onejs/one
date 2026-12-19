import { expect, test } from 'bun:test'
import { findModule, insideNestedProject } from './sources'
import type { ModuleInfo } from './javascript'

test('the walk to a nested project stops at the root, relative or at a drive', () => {
  const asked: string[] = []
  const exists = (path: string) => {
    asked.push(path)
    return false
  }
  expect(insideNestedProject('src/views/home.tsx', exists)).toBe(false)
  expect(insideNestedProject('C:/shared/x.ts', exists)).toBe(false)
  expect(asked).toEqual([
    'src/views/one.config.ts',
    'src/views/vite.config.ts',
    'src/views/package.json',
    'src/one.config.ts',
    'src/vite.config.ts',
    'src/package.json',
    'C:/shared/one.config.ts',
    'C:/shared/vite.config.ts',
    'C:/shared/package.json',
    'C:/one.config.ts',
    'C:/vite.config.ts',
    'C:/package.json',
  ])
})

test('a file below a nested project’s package is inside it', () => {
  expect(
    insideNestedProject(
      'packages/kit/src/index.ts',
      (path) => path === 'packages/kit/package.json',
    ),
  ).toBe(true)
})

test('a relative import finds its module by the `/`-separated key, on every host', () => {
  const home: ModuleInfo = { browser: false, boundary: 'shared', imports: [] }
  const index: ModuleInfo = { browser: false, boundary: 'client', imports: [] }
  const modules = new Map([
    ['src/views/home.tsx', home],
    ['src/lib/index.ts', index],
  ])
  const lookup = (path: string) => modules.get(path)
  expect(findModule(lookup, 'src/app.tsx', './views/home', 'all')).toBe(home)
  expect(findModule(lookup, 'src/views/home.tsx', '../lib', 'all')).toBe(index)
  expect(findModule(lookup, 'src/app.tsx', 'react', 'all')).toBeUndefined()
})
