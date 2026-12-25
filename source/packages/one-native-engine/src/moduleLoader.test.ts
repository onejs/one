import { expect, test } from 'bun:test'
import { pathFunctions } from '@one/bundler/host-paths'
import { createModuleLoader } from './moduleLoader'
import type { ModuleDefinition } from './types'

test('a module’s __dirname is its id’s folder, on a Windows host as on a POSIX one', () => {
  const folders = new Map<string, string>()
  const module = (
    id: string,
    dependencies: Record<string, string> = {},
  ): ModuleDefinition => ({
    id,
    format: 'cjs',
    dependencies,
    factory(_module, _exports, require, _register, _signature, _filename, dirname) {
      folders.set(id, dirname)
      for (const specifier of Object.keys(dependencies)) require(specifier)
    },
  })
  const posix = '/app/src/App.tsx'
  const windows = pathFunctions('win32').moduleId('C:\\app\\src\\screens\\Home.tsx')
  createModuleLoader(null).start(
    [module(posix, { './screens/Home': windows }), module(windows)],
    posix,
  )
  expect(folders).toEqual(
    new Map([
      [posix, '/app/src'],
      [windows, 'C:/app/src/screens'],
    ]),
  )
})
