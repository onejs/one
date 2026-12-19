import { expect, test } from 'bun:test'
import { win32 } from 'node:path'
import { typeDiagnostics } from './typeDiagnostics'

const root = 'C:\\app'
const config = 'C:\\app\\tsconfig.json'
const noNestedProject = () => false

test('a Windows type checker’s CRLF lines each read as one diagnostic', () => {
  const output = [
    'src/a.ts(1,2): error TS2322: Type mismatch.',
    'src/b.ts(3,4): error TS2304: Cannot find name.',
  ].join('\r\n')
  expect(typeDiagnostics(output, root, config, noNestedProject, win32)).toEqual({
    recognized: true,
    diagnostics: [
      {
        code: 'TS2322',
        severity: 'error',
        file: 'src/a.ts',
        line: 1,
        column: 2,
        message: 'Type mismatch.',
      },
      {
        code: 'TS2304',
        severity: 'error',
        file: 'src/b.ts',
        line: 3,
        column: 4,
        message: 'Cannot find name.',
      },
    ],
  })
})

test('a file the checker names by a Windows path reads `/`-separated, and dependency source stays out', () => {
  const output = [
    'C:\\app\\src\\views\\home.tsx(5,6): error TS2339: Missing property.',
    'C:\\app\\node_modules\\kit\\src\\index.ts(1,1): error TS1005: Expected token.',
    'C:\\app\\node_modules\\kit\\index.d.ts(2,3): error TS2304: Cannot find name.',
    'C:\\shared\\types\\kit.d.ts(4,5): error TS2304: Cannot find name.',
  ].join('\r\n')
  expect(
    typeDiagnostics(output, root, config, noNestedProject, win32).diagnostics.map(
      ({ file }) => file,
    ),
  ).toEqual([
    'src/views/home.tsx',
    'node_modules/kit/index.d.ts',
    '../shared/types/kit.d.ts',
  ])
})

test('a file outside the app, on its drive or another, is not the app’s', () => {
  const output = [
    'C:\\shared\\x.ts(1,1): error TS2322: Outside.',
    'D:\\shared\\y.ts(1,1): error TS2322: Another drive.',
  ].join('\r\n')
  expect(typeDiagnostics(output, root, config, noNestedProject, win32)).toEqual({
    recognized: true,
    diagnostics: [],
  })
})

test('a file of a nested project is that project’s, asked by its `/`-separated config path', () => {
  const asked: string[] = []
  const output = 'C:\\app\\packages\\kit\\src\\index.ts(1,1): error TS2322: Nested.'
  const exists = (path: string) => {
    asked.push(path)
    return path === 'packages/kit/package.json'
  }
  expect(typeDiagnostics(output, root, config, exists, win32).diagnostics).toEqual([])
  expect(asked).toContain('packages/kit/package.json')
})

test('a project error names the config, and unrecognized output is reported as such', () => {
  expect(
    typeDiagnostics(
      'error TS5083: Cannot read file.',
      root,
      config,
      noNestedProject,
      win32,
    ).diagnostics.map(({ file }) => file),
  ).toEqual(['tsconfig.json'])
  expect(
    typeDiagnostics('Segmentation fault', root, config, noNestedProject, win32),
  ).toEqual({
    recognized: false,
    diagnostics: [],
  })
})
