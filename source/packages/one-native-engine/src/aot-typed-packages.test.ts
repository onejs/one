import { expect, test } from 'bun:test'
import { installedModule } from './aot-typed-packages'

test('a module id names its installed package from a Windows path as from a POSIX one', () => {
  expect(
    installedModule('C:\\app\\node_modules\\react\\cjs\\react.production.js'),
  ).toEqual({
    packageRoot: 'C:/app/node_modules/react',
    name: 'react',
    path: 'cjs/react.production.js',
  })
  expect(installedModule('/app/node_modules/@scope/kit/lib/index.js')).toEqual({
    packageRoot: '/app/node_modules/@scope/kit',
    name: '@scope/kit',
    path: 'lib/index.js',
  })
  expect(installedModule('C:\\app\\node_modules\\a\\node_modules\\b\\x.js')?.name).toBe(
    'b',
  )
  expect(installedModule('C:\\app\\src\\App.tsx')).toBeUndefined()
})
