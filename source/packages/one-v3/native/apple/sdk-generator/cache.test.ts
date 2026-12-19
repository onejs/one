import { expect, test } from 'bun:test'
import { generatorBinary } from './cache'

test('a compiled executable hashes its own binary, on Windows as on POSIX', () => {
  expect(generatorBinary('B:/~BUN/root/one.exe', 'C:\\tools\\one.exe')).toBe(
    'C:\\tools\\one.exe',
  )
  expect(generatorBinary('/$bunfs/root/one', '/usr/local/bin/one')).toBe(
    '/usr/local/bin/one',
  )
})

test('a generator run from source hashes its entry', () => {
  expect(generatorBinary('C:\\one\\cli.ts', 'C:\\bun\\bun.exe')).toBe('C:\\one\\cli.ts')
  expect(generatorBinary('/one/cli.ts', '/usr/local/bin/bun')).toBe('/one/cli.ts')
})
