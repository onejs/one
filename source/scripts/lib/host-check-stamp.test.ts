import { expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, realpathSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, parse } from 'node:path'
import { removeRetryingSync } from '@one/bundler/host-files'
import { readRecordedPathsFile, withRealParent } from './host-check-stamp'

test('a file directly in a root folder keeps its whole name, on Windows as on POSIX', () => {
  const root = parse(process.cwd()).root
  expect(withRealParent(join(root, 'package.json'), root)).toBe(
    join(root, 'package.json'),
  )
  expect(withRealParent(join(root, 'link', 'package.json'), join(root, 'real'))).toBe(
    join(root, 'real', 'package.json'),
  )
})

test('recorded paths read relative to the repository, and paths outside it drop', () => {
  const repository = realpathSync(mkdtempSync(join(tmpdir(), 'host-check-stamp-')))
  try {
    mkdirSync(join(repository, 'src'))
    writeFileSync(join(repository, 'src', 'index.ts'), '')
    const recorded = join(repository, 'recorded.txt')
    writeFileSync(
      recorded,
      [
        join(repository, 'src', 'index.ts'),
        dirname(repository),
        join(repository, 'node_modules', 'react', 'index.js'),
        '',
      ].join('\r\n'),
    )
    expect(readRecordedPathsFile(repository, recorded)).toEqual(['src/index.ts'])
  } finally {
    removeRetryingSync(repository, { recursive: true, force: true })
  }
})
