import { expect, test } from 'bun:test'
import { join, resolve } from 'node:path'
import {
  emittedPath,
  isBundledDependency,
  packageSpecifier,
  repoRelative,
} from './pack-web'

const repo = resolve(import.meta.dir, '../../..')

test('a module below the repository reads by its `/` path on every host', () => {
  expect(repoRelative(join(repo, 'packages', 'one-v3', 'src', 'index.ts'))).toBe(
    'packages/one-v3/src/index.ts',
  )
})

test('the framework’s sources land in the packed package’s own folder on every host', () => {
  const dist = join(repo, 'stage', 'dist-lib')
  expect(emittedPath(dist, join(repo, 'packages', 'one-v3', 'src', 'router.tsx'))).toBe(
    join(dist, 'packages', 'one', 'src', 'router.js'),
  )
  expect(emittedPath(dist, join(repo, 'packages', 'one-bundler', 'src', 'web.mjs'))).toBe(
    join(dist, 'packages', 'one-bundler', 'src', 'web.mjs'),
  )
})

test('a packed file is reached by a `/` specifier on every host', () => {
  const stage = join(repo, 'stage')
  expect(packageSpecifier(stage, join(stage, 'dist-lib', 'one-stage.js'))).toBe(
    './dist-lib/one-stage.js',
  )
  expect(packageSpecifier(join(stage, 'bin'), join(stage, 'dist-lib', 'cli.js'))).toBe(
    '../dist-lib/cli.js',
  )
})

test('a module of a bundled dependency is told by the host’s name for it as by its module path', () => {
  expect(
    isBundledDependency(
      join('/app/node_modules/react-refresh/cjs/runtime.development.js'),
    ),
  ).toBe(true)
  expect(isBundledDependency('/app/node_modules/tinyest-for-wgsl/dist/index.js')).toBe(
    true,
  )
  expect(isBundledDependency(join('/app/node_modules/react/index.js'))).toBe(false)
})
