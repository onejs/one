import { expect, test } from 'bun:test'
import { realpathSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { csstypeImport, isNestedModule, packsDeclaration } from './emit-app-types'

const repo = realpathSync(resolve(import.meta.dir, '../../..'))

test('a declaration of a packed workspace package keeps its import on every host', () => {
  expect(packsDeclaration(join(repo, 'packages', 'one-bundler', 'src', 'types.ts'))).toBe(
    true,
  )
  expect(packsDeclaration(join(repo, 'packages', 'one-v3', 'src', 'index.ts'))).toBe(true)
  expect(packsDeclaration(join(repo, 'packages', 'peach-engine', 'index.ts'))).toBe(false)
})

test('a copied package leaves out the node_modules nested below it on every host', () => {
  const source = join(repo, 'node_modules', '@types', 'react')
  expect(
    isNestedModule(source, join(source, 'node_modules', 'csstype', 'index.d.ts')),
  ).toBe(true)
  expect(isNestedModule(source, join(source, 'ts5.0', 'index.d.ts'))).toBe(false)
})

test('the packed React declarations import the packed csstype by a `/` specifier', () => {
  const output = join(repo, 'dist-types')
  expect(csstypeImport(join(output, 'react', 'index.d.ts'), output)).toBe(
    '../csstype/index.js',
  )
  expect(csstypeImport(join(output, 'react', 'ts5.0', 'index.d.ts'), output)).toBe(
    '../../csstype/index.js',
  )
})
