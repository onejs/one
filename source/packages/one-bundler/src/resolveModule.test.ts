import { expect, test } from 'bun:test'
import { createModuleResolver } from './resolveModule'

test('a resolver on Windows asks Bun by host paths and answers module paths', () => {
  const asked: unknown[] = []
  const resolve = createModuleResolver(
    {},
    {
      platform: 'win32',
      resolveSync(specifier, directory, { moduleRoots, aliases }) {
        asked.push({ specifier, directory, moduleRoots, aliases })
        return 'C:\\app\\node_modules\\kit\\index.js'
      },
    },
  )({
    modules: ['node_modules', 'C:/app/node_modules'],
    alias: { react: 'C:/app/node_modules/react' },
  })
  expect(resolve('C:/app/src/page.tsx', 'kit')).toEqual({
    path: 'C:/app/node_modules/kit/index.js',
  })
  resolve('C:/app/src/page.tsx', 'C:/app/src/theme')
  const profile = {
    directory: 'C:\\app\\src',
    moduleRoots: ['node_modules', 'C:\\app\\node_modules'],
    aliases: [{ name: 'react', target: 'C:\\app\\node_modules\\react' }],
  }
  expect(asked).toEqual([
    { specifier: 'kit', ...profile },
    { specifier: 'C:\\app\\src\\theme', ...profile },
  ])
})

test('a module the resolver cannot find is an error and an ignored one has no path', () => {
  const answers = [
    () => '',
    () => {
      throw new Error('Cannot find module kit')
    },
  ]
  const resolve = createModuleResolver(
    {},
    { platform: 'win32', resolveSync: () => answers.shift()!() },
  )({})
  expect(resolve('C:/app/page.tsx', 'kit')).toEqual({ ignored: true })
  expect(resolve('C:/app/page.tsx', 'kit')).toEqual({ error: 'Cannot find module kit' })
})
