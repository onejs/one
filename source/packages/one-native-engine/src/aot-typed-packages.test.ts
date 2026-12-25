import { expect, test } from 'bun:test'
import { pathFunctions } from '@one/bundler/host-paths'
import { installedModule } from './aot-typed-packages'

const { moduleId } = pathFunctions('win32')

test('a module id names its installed package from a Windows path as from a POSIX one', () => {
  expect(
    installedModule(moduleId('C:\\app\\node_modules\\react\\cjs\\react.production.js')),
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
  expect(
    installedModule(moduleId('C:\\app\\node_modules\\a\\node_modules\\b\\x.js'))?.name,
  ).toBe('b')
  expect(installedModule(moduleId('C:\\app\\src\\App.tsx'))).toBeUndefined()
})
