import { expect, test } from 'bun:test'
import { tmpdir } from 'node:os'
import { join, resolve } from '@one/bundler/host-paths'
import { packageModuleFile } from './androidModuleInputs'

test('a module path that leaves its package is refused on every host', () => {
  const base = join(tmpdir(), 'kit')
  for (const path of [join('..', 'other', 'Module.kt'), '..', '../other/Module.kt'])
    expect(() => packageModuleFile('kit', base, path)).toThrow(
      'kit: Android module path must be relative to its package',
    )
  expect(packageModuleFile('kit', base, 'android/Module.kt')).toBe(
    resolve(base, 'android/Module.kt'),
  )
})
