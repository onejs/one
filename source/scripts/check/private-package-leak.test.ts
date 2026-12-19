import { afterEach, beforeEach, expect, test } from 'bun:test'
import { createHash } from 'node:crypto'
import { mkdirSync, mkdtempSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { removeRetryingSync } from '@one/host-paths/files'
import type { Metafile, OutputFile } from 'esbuild'
import { findPrivatePackageLeaks, publicOriginReceipt } from './private-package-leak'

const repo = resolve(import.meta.dir, '../..')
const contents = new TextEncoder().encode('export const value = 1\n')

function bundle(output: string, input: string): [Metafile, OutputFile[]] {
  const metafile: Metafile = {
    inputs: { [input]: { bytes: contents.length, imports: [] } },
    outputs: {
      [output]: {
        bytes: contents.length,
        inputs: { [input]: { bytesInOutput: contents.length } },
        imports: [],
        exports: ['value'],
      },
    },
  }
  const file: OutputFile = {
    path: output,
    contents,
    hash: '',
    get text() {
      return new TextDecoder().decode(contents)
    },
  }
  return [metafile, [file]]
}

let directory: string
let cache: string | undefined
beforeEach(() => {
  directory = mkdtempSync(join(tmpdir(), 'private-package-leak-'))
  cache = process.env.CONTRAST_NO_CHECK_CACHE
  process.env.CONTRAST_NO_CHECK_CACHE = '1'
})
afterEach(() => {
  removeRetryingSync(directory, { recursive: true, force: true })
  if (cache === undefined) delete process.env.CONTRAST_NO_CHECK_CACHE
  else process.env.CONTRAST_NO_CHECK_CACHE = cache
})

test('a receipt names its outputs and inputs in their `/` form on every host', () => {
  const [metafile, files] = bundle(
    join(directory, 'dist-lib', 'index.js'),
    join(repo, 'packages', 'one-host-paths', 'src', 'hostPaths.ts'),
  )
  expect(JSON.parse(publicOriginReceipt(metafile, files, directory)).outputs).toEqual({
    'dist-lib/index.js': {
      sha256: createHash('sha256').update(contents).digest('hex'),
      inputs: ['packages/one-host-paths/src/hostPaths.ts'],
    },
  })
})

test('a bundle that carries the private engine is refused on every host', () => {
  const [metafile, files] = bundle(
    join(directory, 'index.js'),
    join(repo, 'packages', 'peach-engine', 'package.json'),
  )
  expect(() => publicOriginReceipt(metafile, files, directory)).toThrow(
    'bundled private engine input: packages/peach-engine/package.json',
  )
})

test('a bundle input outside the source tree is refused on every host', () => {
  const [metafile, files] = bundle(
    join(directory, 'index.js'),
    join(repo, '..', 'LICENSE'),
  )
  expect(() => publicOriginReceipt(metafile, files, directory)).toThrow(
    'bundle input is outside the selected source tree',
  )
})

// a packed peachsim ships its installer alone, and its receipts are read whatever it packs
const packedFiles = ['install.mjs', 'package.json']

function packageWithReceipt(file: string) {
  writeFileSync(join(directory, 'package.json'), JSON.stringify({ name: 'peachsim' }))
  writeFileSync(join(directory, 'install.mjs'), contents)
  const output = join(directory, 'dist-lib')
  mkdirSync(output)
  writeFileSync(join(output, 'index.js'), contents)
  writeFileSync(
    join(output, 'public-origins.json'),
    JSON.stringify({
      version: 1,
      outputs: {
        [file]: {
          sha256: createHash('sha256').update(contents).digest('hex'),
          inputs: [],
        },
      },
    }),
  )
}

test('a receipt’s output inside the package is taken on every host', () => {
  packageWithReceipt('index.js')
  expect(findPrivatePackageLeaks(directory, packedFiles)).toEqual([])
})

test('a receipt’s output outside the package is refused', () => {
  packageWithReceipt('../index.js')
  expect(() => findPrivatePackageLeaks(directory, packedFiles)).toThrow(
    'invalid output path ../index.js',
  )
})
