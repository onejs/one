import { afterEach, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from '@one/host-paths/path'
import {
  CLIENT_PREFIX,
  collectLoaderJSXRegistrationImports,
  UNIVERSAL_ID,
} from './loaderJSXTransform'
import { parseSync } from './oxc'

const directories: string[] = []
afterEach(() => {
  for (const directory of directories.splice(0))
    rmSync(directory, { recursive: true, force: true })
})

const importedSpecifiers = (imports: readonly string[]) =>
  imports.map((statement) => {
    const [declaration] = parseSync('registrations.js', statement).program.body
    if (declaration?.type !== 'ImportDeclaration')
      throw new Error(`not an import: ${statement}`)
    return declaration.source.value
  })

// the parser's first call loads and compiles its WebAssembly module, seconds on a cold machine
const coldParserTimeout = 30_000

// on Windows `\build\fonts` is two folders whose path holds `\b` and `\f`, on POSIX one folder
// whose name holds them
test(
  'a client module registers under its own path whatever characters the path holds',
  async () => {
    const root = mkdtempSync(join(tmpdir(), 'one-loader-jsx-'))
    directories.push(root)
    const folder = join(root, '\\build\\fonts')
    mkdirSync(folder, { recursive: true })
    const client = join(folder, 'Counter.tsx')
    writeFileSync(client, "'use client'\nexport function Counter() { return null }\n")
    const route = join(root, 'route.tsx')
    const source = "import { Link } from 'one'\nimport { Counter } from './Counter'\n"
    const imports = await collectLoaderJSXRegistrationImports(
      parseSync(route, source).program,
      route,
      async (specifier) => (specifier === './Counter' ? { id: client } : undefined),
    )
    expect(importedSpecifiers(imports)).toEqual([UNIVERSAL_ID, CLIENT_PREFIX + client])
  },
  coldParserTimeout,
)
