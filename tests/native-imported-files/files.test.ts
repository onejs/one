import { expect, test } from 'bun:test'
import { mkdtemp, rm, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { createCompilerPipeline } from '../../source/packages/one-bundler/src/pipeline'
import type { CompilerPlugin } from '../../source/packages/one-bundler/src/types'
import { nativeAssetPlugin } from '../../source/packages/one-native-engine/src/assets'
import { nativeAssetModule } from '../../source/packages/one-native-engine/src/nativeAssets'

const asset = nativeAssetPlugin((file) => ({ contents: `asset ${file}`, loader: 'js' }))
const queries: CompilerPlugin = {
  name: 'queries',
  load: {
    filter: /\.graphql$/,
    run: (file) => ({ contents: `query ${file}`, loader: 'js' }),
  },
}

function load(plugins: CompilerPlugin[], id: string, virtual = false) {
  const pipeline = createCompilerPipeline(
    plugins,
    { name: 'android', consumer: 'client', mode: 'production', platform: 'android' },
    (file) => `source ${file}`,
  )
  return pipeline(id, virtual)
}

test.each(['/app/picture.png', '/app/animation.riv', '/app/LICENSE'])(
  '%s ships as an asset',
  async (file) => {
    expect((await load([asset, queries], file)).contents).toBe(`asset ${file}`)
  },
)

test('a file a loader or a plugin takes is no asset', async () => {
  const taken = ['/app/page.tsx', '/app/data.json', '/app/list.graphql'].map((file) =>
    load([asset, queries], file),
  )
  expect((await Promise.all(taken)).map(({ contents }) => contents)).toEqual([
    'source /app/page.tsx',
    'source /app/data.json',
    'query /app/list.graphql',
  ])
})

test('what is no file, or has no plugin for assets, still stops the build', () => {
  expect(() => load([asset], 'made.riv', true)).toThrow('no plugin loaded virtual')
  expect(() => load([queries], '/app/animation.riv')).toThrow('no plugin loaded file')
})

test('an asset without an extension has a name both platforms package', async () => {
  const folder = await mkdtemp(join(tmpdir(), 'native-imported-files-'))
  try {
    await writeFile(join(folder, 'LICENSE'), 'the terms')
    const packaged = new Map<string, Uint8Array>()
    await nativeAssetModule(join(folder, 'LICENSE'), folder, 'android', false, packaged)
    expect([...packaged.keys()]).toEqual([expect.stringMatching(/^[0-9a-f]{32}@1x\.bin$/)])
  } finally {
    await rm(folder, { recursive: true })
  }
})
