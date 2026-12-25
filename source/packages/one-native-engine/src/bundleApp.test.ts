import { afterAll, expect, test } from 'bun:test'
import { mkdtempSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from '@one/bundler/host-paths'
import { bundleReleaseAot } from './bundleApp'

// Bun opens the entry's folder, whatever a plugin answers for the entry
const root = mkdtempSync(join(tmpdir(), 'one-release-aot-'))
afterAll(() => rmSync(root, { recursive: true, force: true }))

test('a release bundles the graph’s modules by the paths the graph names them', async () => {
  const app = join(root, 'app.tsx')
  const kit = join(root, 'node_modules/kit/index.js')
  const code = await bundleReleaseAot({
    entry: app,
    define: {},
    modules: [
      {
        id: app,
        loader: 'ts',
        contents: "import { kit } from 'kit'\nglobalThis.answer = kit",
        dependencies: { kit },
      },
      { id: kit, loader: 'js', contents: "export const kit = 'found'", dependencies: {} },
    ],
  })
  expect(code).toContain('found')
})
