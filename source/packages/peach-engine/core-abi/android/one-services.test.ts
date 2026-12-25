import { afterAll, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { files } from './one-services'

const root = mkdtempSync(join(tmpdir(), 'one-services-'))
afterAll(() => rmSync(root, { recursive: true, force: true }))

test('a nested source is named by its `/`-separated path on every host', () => {
  const store = join(root, 'dev', 'onejs', 'store')
  mkdirSync(store, { recursive: true })
  writeFileSync(join(store, 'PlayBilling.kt'), '')
  writeFileSync(join(root, 'OneAutolinking.cpp'), '')
  writeFileSync(join(store, 'nested.cpp'), '')
  expect(files(root, /\.kt$/).map(({ file }) => file)).toEqual([
    'dev/onejs/store/PlayBilling.kt',
  ])
  expect(files(root, /^[^/]+\.cpp$/).map(({ file }) => file)).toEqual([
    'OneAutolinking.cpp',
  ])
})
