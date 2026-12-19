import { afterAll, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import { androidKotlinRouteSource } from './androidKotlinRoutes'

const routes = mkdtempSync(join(tmpdir(), 'one-kotlin-routes-'))
afterAll(() => rmSync(routes, { recursive: true, force: true }))

function route(name: string) {
  const file = join(routes, 'settings', name)
  mkdirSync(join(routes, 'settings'), { recursive: true })
  writeFileSync(
    file,
    'package app\n\nimport androidx.compose.runtime.Composable\n\n@Composable\nfun Settings() {}\n',
  )
  return file
}

test('a Kotlin layout is refused by its host path, on Windows as on POSIX', () => {
  expect(() => androidKotlinRouteSource(route('_layout.kt'))).toThrow(
    'Android Kotlin native routes currently support pages',
  )
})

test('a Kotlin page imports its view by the `/` form of its path', () => {
  const file = route('index.kt')
  expect(androidKotlinRouteSource(file)).toContain(
    `import { Settings as NativePage } from ${JSON.stringify(posixSeparators(file))}`,
  )
})
