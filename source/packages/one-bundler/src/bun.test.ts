import { afterAll, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, realpathSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, modulePath } from '@one/host-paths/path'
import { createBunPlugin } from './bun'

const root = modulePath(
  realpathSync.native(mkdtempSync(join(tmpdir(), 'one-bun-plugin-'))),
)
afterAll(() => rmSync(root, { recursive: true, force: true }))

const entry = join(root, 'src/entry.ts')
const kit = join(root, 'node_modules/kit/index.ts')
for (const [file, contents] of [
  [
    entry,
    "import { kit } from 'kit'\nimport { theme } from './theme'\nconsole.log(kit, theme)\n",
  ],
  [kit, "export const kit = 'as published'\n"],
  [join(root, 'src/theme.ts'), "export const theme = 'dark'\n"],
] as const) {
  mkdirSync(join(file, '..'), { recursive: true })
  writeFileSync(file, contents)
}

const environment = {
  name: 'client',
  consumer: 'client',
  mode: 'production',
  platform: 'web',
} as const

test('a plugin meets each file by one `/`-separated path, whether Bun or a plugin resolved it', async () => {
  const importers = new Set<string>()
  const loaded: string[] = []
  const host = createBunPlugin(
    [
      {
        name: 'kit',
        resolve(specifier, importer) {
          if (importer) importers.add(importer)
          if (specifier === 'kit') return { kind: 'file', path: kit }
        },
        load: {
          filter: /\/node_modules\/kit\//,
          run: () => ({ contents: "export const kit = 'as loaded'", loader: 'ts' }),
        },
        transform: {
          filter: /\.ts$/,
          run: (_module, id) => void loaded.push(id),
        },
      },
    ],
    environment,
  )
  const result = await Bun.build({ entrypoints: [entry], plugins: [host.plugin] })
  expect(result.success).toBe(true)
  expect(loaded.sort()).toEqual([kit, entry, join(root, 'src/theme.ts')])
  expect([...importers]).toEqual([entry])
  const [output] = result.outputs
  const code = await output?.text()
  expect(code).toContain('as loaded')
  expect(code).not.toContain('as published')
})

test('an output’s map names its sources by their module paths', () => {
  const { mapOutput } = createBunPlugin([], environment)
  const map = mapOutput(
    {
      version: 3,
      names: [],
      mappings: 'AAAA',
      sources: ['../src/entry.ts', entry, 'one-virtual:page'],
    },
    join(root, 'dist/entry.js'),
  )
  expect(map.sources).toEqual([entry, entry, 'one-virtual:page'])
})
