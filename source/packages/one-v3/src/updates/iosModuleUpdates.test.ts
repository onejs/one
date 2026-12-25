import { expect, test } from 'bun:test'
import { join, resolve } from '@one/bundler/host-paths'
import type { NativeAotGraph, NativeAotModule } from '@one/native-engine/types'
import { bindIOSModuleUpdates } from './iosModuleUpdates'

const root = resolve('app')
const output = join(root, '.one', 'ios')
const app = join(root, 'src', 'app.tsx')
const page = join(root, 'src', 'routes', 'index.tsx')
const react = join(root, 'node_modules', 'react', 'index.js')
const routes = join(output, 'routes.ts')
const bindings = join(output, 'bindings.ts')

function module(id: string, dependencies: Record<string, string> = {}): NativeAotModule {
  return { id, contents: '', loader: 'js', dependencies }
}

function bind(modules: NativeAotModule[]) {
  const graph: NativeAotGraph = { entry: app, define: {}, modules }
  return bindIOSModuleUpdates(graph, root, { bindings, app, output })
}

test('module keys are `/`-separated and name where each module lives, on every host', () => {
  const contract = bind([
    module(bindings),
    module(app, { './routes/index': page, react, './routes': routes }),
    module(page, { react }),
    module(react),
    module(routes),
  ])
  expect(contract.app).toBe('app:src/app.tsx')
  expect(Object.keys(contract.modules).sort()).toEqual([
    'app:src/app.tsx',
    'app:src/routes/index.tsx',
    'gen:routes.ts',
    'package:react/index.js',
  ])
  expect(contract.modules['app:src/app.tsx']?.imports).toEqual([
    'app:src/routes/index.tsx',
    'gen:routes.ts',
    'package:react/index.js',
  ])
})

test('a module on another drive is never keyed as generated', () => {
  const elsewhere = 'Q:/shared/theme.ts'
  const contract = bind([
    module(bindings),
    module(app, { theme: elsewhere }),
    module(elsewhere),
  ])
  const keys = Object.keys(contract.modules)
  expect(keys).toHaveLength(2)
  expect(keys.some((key) => key.startsWith('gen:'))).toBe(false)
})
