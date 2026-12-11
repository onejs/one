import { existsSync } from 'node:fs'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { buildIosFacades } from '../../../packages/one/codegen/sdk/build'
import { importedBindings } from '../../../packages/one/codegen/sdk/selection'

const app = fileURLToPath(new URL('..', import.meta.url))
const out = fileURLToPath(new URL('../../../packages/one/dist/esm/ios', import.meta.url))
const bindings = importedBindings(app)
for (const [framework, symbols] of bindings) {
  if (symbols && [...symbols].some((symbol) => !existsSync(join(out, framework, symbol + '.mjs')))) {
    await buildIosFacades(out, bindings)
    break
  }
}
