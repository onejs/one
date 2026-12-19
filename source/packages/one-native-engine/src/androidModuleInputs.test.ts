import { expect, test } from 'bun:test'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { packageModuleFile } from './androidModuleInputs'

// `relative()` gives `..\other` on Windows and `../other` elsewhere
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
