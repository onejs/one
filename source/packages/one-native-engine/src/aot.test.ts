import { afterEach, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { nativeTypeScriptSource } from './aot'

const directories: string[] = []
afterEach(() => {
  for (const directory of directories.splice(0))
    rmSync(directory, { recursive: true, force: true })
})

// the host writes the path below the package with `\` on Windows and `/` elsewhere
test('a published module maps back to the source its package names on every host', () => {
  const directory = mkdtempSync(join(tmpdir(), 'one-aot-source-'))
  directories.push(directory)
  writeFileSync(
    join(directory, 'package.json'),
    JSON.stringify({ name: 'kit', source: 'src/index.ts' }),
  )
  mkdirSync(join(directory, 'dist', 'esm'), { recursive: true })
  mkdirSync(join(directory, 'src'))
  writeFileSync(join(directory, 'dist', 'esm', 'index.js'), '')
  writeFileSync(join(directory, 'src', 'index.ts'), '')
  expect(
    nativeTypeScriptSource(join(directory, 'dist', 'esm', 'index.js'), 'android'),
  ).toBe(join(directory, 'src', 'index.ts'))
})
