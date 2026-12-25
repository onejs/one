import { expect, test } from 'bun:test'
import { modulePathBuilder, type ModuleBuilder } from './modulePathBuilder'

type Hook<Name extends keyof ModuleBuilder> = {
  constraints: Bun.PluginConstraints
  run: Parameters<ModuleBuilder[Name]>[1]
}
type Hooks = { load: Hook<'onLoad'>[]; resolve: Hook<'onResolve'>[] }

function builder() {
  const hooks: Hooks = { load: [], resolve: [] }
  const host: ModuleBuilder = {
    onLoad: (constraints, run) => void hooks.load.push({ constraints, run }),
    onResolve: (constraints, run) => void hooks.resolve.push({ constraints, run }),
  }
  return { hooks, host }
}

test('a plugin on Windows reads module paths and answers Bun in the host’s form', () => {
  const { hooks, host } = builder()
  const asked: unknown[] = []
  modulePathBuilder(host, 'win32').onResolve({ filter: /.*/ }, ({ path, importer }) => {
    asked.push([path, importer])
    return { path: 'C:/app/src/page.tsx' }
  })
  const [hook] = hooks.resolve
  expect(hook?.run({ path: './page', importer: 'C:\\app\\src\\index.ts' })).toEqual({
    path: 'C:\\app\\src\\page.tsx',
  })
  expect(hook?.run({ path: 'C:\\app\\index.ts', importer: '' })).toBeDefined()
  expect(asked).toEqual([
    ['./page', 'C:/app/src/index.ts'],
    ['C:/app/index.ts', ''],
  ])
})

test('an external import and a virtual module keep the name their plugin gave', () => {
  const { hooks, host } = builder()
  const answers: Bun.OnResolveResult[] = [
    { path: 'C:/app/kit.mjs', external: true },
    { path: 'server-entry', namespace: 'one-virtual' },
  ]
  modulePathBuilder(host, 'win32').onResolve({ filter: /.*/ }, () => answers.shift())
  const [hook] = hooks.resolve
  const ask = () => hook?.run({ path: 'kit', importer: 'C:\\app\\index.ts' })
  expect(ask()).toEqual({ path: 'C:/app/kit.mjs', external: true })
  expect(ask()).toEqual({ path: 'server-entry', namespace: 'one-virtual' })
  expect(ask()).toBeUndefined()
})

test('a load filter that names a folder is tested on the module path', () => {
  const { hooks, host } = builder()
  const filter = /\/node_modules\/kit\/.*\.js$/
  modulePathBuilder(host, 'win32').onLoad({ filter, namespace: 'file' }, ({ path }) => ({
    contents: path,
    loader: 'js',
  }))
  const [hook] = hooks.load
  const load = (path: string) => hook?.constraints.filter.test(path) && hook.run({ path })
  expect(load('C:\\app\\node_modules\\kit\\index.js')).toEqual({
    contents: 'C:/app/node_modules/kit/index.js',
    loader: 'js',
  })
  expect(load('C:\\app\\src\\index.js')).toBeUndefined()
})

test('a load filter that names no folder stays Bun’s to test', () => {
  const { hooks, host } = builder()
  modulePathBuilder(host, 'win32').onLoad({ filter: /\.css$/ }, () => undefined)
  expect(hooks.load[0]?.constraints.filter).toEqual(/\.css$/)
})

test('off Windows the builder is Bun’s own', () => {
  const { host } = builder()
  expect(modulePathBuilder(host, 'linux')).toBe(host)
  expect(modulePathBuilder(host, 'darwin')).toBe(host)
})
