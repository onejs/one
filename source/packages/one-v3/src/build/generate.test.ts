import { expect, test } from 'bun:test'
import { join, resolve } from 'node:path'
import { overlapsAuthoredRoutes, relativeSpecifier } from './generate'

const root = resolve('app')
const routes = join(root, 'routes')

test('generated routes inside the routes folder, or around it, are refused', () => {
  expect(overlapsAuthoredRoutes(routes, { kind: 'directory', directory: routes })).toBe(
    true,
  )
  expect(
    overlapsAuthoredRoutes(join(routes, 'generated'), {
      kind: 'directory',
      directory: routes,
    }),
  ).toBe(true)
  expect(overlapsAuthoredRoutes(root, { kind: 'directory', directory: routes })).toBe(
    true,
  )
})

test('generated routes beside the routes folder, or among flat routes, are kept', () => {
  expect(
    overlapsAuthoredRoutes(join(root, 'generated'), {
      kind: 'directory',
      directory: routes,
    }),
  ).toBe(false)
  expect(
    overlapsAuthoredRoutes(join(root, 'routes-generated'), {
      kind: 'directory',
      directory: routes,
    }),
  ).toBe(false)
  expect(
    overlapsAuthoredRoutes(join(root, 'generated'), { kind: 'flat', directory: root }),
  ).toBe(false)
})

test('a generated import names its module by a `/`-separated relative specifier', () => {
  const output = join(root, 'generated')
  expect(relativeSpecifier(output, join(routes, 'blog', 'index.tsx'))).toBe(
    '../routes/blog/index.tsx',
  )
  expect(relativeSpecifier(output, join(output, 'OneRoutes.swift'))).toBe(
    './OneRoutes.swift',
  )
  expect(
    relativeSpecifier(join(output, 'routes'), join(root, '.hidden', 'page.tsx')),
  ).toBe('../../.hidden/page.tsx')
  expect(relativeSpecifier(root, join(root, '.hidden', 'page.tsx'))).toBe(
    './.hidden/page.tsx',
  )
})
