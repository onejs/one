import { afterAll, expect, test } from 'bun:test'
import { mkdir, mkdtemp, rm, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { buildNativeBundle } from './engine'
import { coreNativeCompiler } from './nativeCompiler'
import type { LoadedOneProjectOptions } from '@one/bundler/project-options'

const dependencyRoot = fileURLToPath(new URL('../../one-v3', import.meta.url))
const root = await mkdtemp(join(tmpdir(), 'one-native-conditions-'))
afterAll(() => rm(root, { recursive: true, force: true }))

const gated = join(root, 'node_modules/gated-package')
await mkdir(gated, { recursive: true })
await writeFile(
  join(gated, 'package.json'),
  JSON.stringify({
    name: 'gated-package',
    type: 'module',
    exports: { './gated': { 'app-condition': './gated.js', default: './other.js' } },
  }),
)
await writeFile(join(gated, 'gated.js'), "export const value = 'gated export'\n")
await writeFile(join(gated, 'other.js'), "export const value = 'default export'\n")
await writeFile(
  join(root, 'entry.ts'),
  "import { value } from 'gated-package/gated'\nconsole.log(value)\n",
)

const conditions = { bun: { conditions: ['app-condition'] } } as LoadedOneProjectOptions

test('native builds resolve exports under the app’s bun.conditions', async () => {
  for (const platform of ['android', 'ios'] as const) {
    const compiler = coreNativeCompiler({
      root,
      platform,
      mode: 'production',
      dependencyRoot,
      oneOptions: conditions,
    })
    const { aot } = await buildNativeBundle({
      root,
      entry: join(root, 'entry.ts'),
      platform,
      dependencyRoot,
      cacheDir: join(root, 'cache', platform),
      ...compiler,
    })
    const entry = aot.modules.find((module) => module.id === aot.entry)
    expect(entry?.dependencies['gated-package/gated']).toEndWith(
      '/node_modules/gated-package/gated.js',
    )
  }
})

test('plain native builds keep one-native beside the app’s conditions', () => {
  const plain = {
    ...conditions,
    native: { reactNative: false },
  } as LoadedOneProjectOptions
  const options = { root, platform: 'android', mode: 'production', dependencyRoot } as const
  expect(coreNativeCompiler({ ...options, oneOptions: plain }).conditions).toEqual([
    'one-native',
    'app-condition',
  ])
  expect(coreNativeCompiler(options).conditions).toBeUndefined()
})
