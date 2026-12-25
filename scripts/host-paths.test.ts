import { expect, test } from 'bun:test'
import { resolve } from 'node:path'
import { checkHostPaths, hostPathFailures } from './host-paths'

const reader = 'one-native-engine/src/reader.ts'

test('a module path tested on its folders as node made it is refused', () => {
  const source = `import { existsSync } from 'node:fs'
import { join } from 'node:path'
export const installed = (id: string) => id.includes('/node_modules/') && existsSync(join(id, 'a'))
`
  expect(hostPathFailures(reader, source)).toEqual([
    `${reader}:2 node:path beside module ids: import from @one/bundler/host-paths`,
  ])
  expect(
    hostPathFailures(reader, source.replace('node:path', '@one/bundler/host-paths')),
  ).toEqual([])
})

test('a compiler plugin that takes node:path whole or in part is refused', () => {
  const plugin = "import type { CompilerPlugin } from '@one/bundler'\n"
  for (const clause of [
    'path',
    '* as path',
    '{ basename, relative }',
    '{\n  resolve,\n}',
  ])
    expect(
      hostPathFailures(reader, plugin + `import ${clause} from 'node:path'\n`),
    ).toHaveLength(1)
  expect(
    hostPathFailures(reader, plugin + "import { basename, posix } from 'node:path'\n"),
  ).toEqual([])
})

test('a separator turned around or compared where a path is read is refused', () => {
  expect(
    hostPathFailures(
      reader,
      "import { posixSeparators } from '@one/bundler/host-paths'\nimport { sep } from 'node:path'\n",
    ),
  ).toEqual([
    `${reader}:1 posixSeparators: take the path from @one/bundler/host-paths instead`,
    `${reader}:2 sep: a module path has '/' between its folders on every host`,
  ])
  expect(
    hostPathFailures(
      reader,
      "import * as path from 'node:path'\nexport const inside = (file: string) => file + path.sep\n",
    ),
  ).toEqual([`${reader}:1 sep: a module path has '/' between its folders on every host`])
})

test('a program that hands paths to a `/` tool, and one that compares host paths, keep theirs', () => {
  expect(
    hostPathFailures(
      'peach-engine/core-abi/android/wsl.ts',
      "import { posixSeparators } from '@one/bundler/host-paths'\n",
    ),
  ).toEqual([])
  expect(
    hostPathFailures(
      'peach-engine/core-abi/build/zip.ts',
      "import { sep } from 'node:path'\n",
    ),
  ).toEqual([])
})

test('the source holds to it', async () => {
  expect(await checkHostPaths(resolve(import.meta.dir, '..'))).toEqual([])
})
