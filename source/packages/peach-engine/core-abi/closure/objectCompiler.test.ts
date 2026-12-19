import { afterEach, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { createObjectCompiler, portablePaths } from './objectCompiler'

const folders: string[] = []
const buildersRoot = process.env.CONTRAST_BUILDERS_ROOT
afterEach(() => {
  for (const folder of folders.splice(0)) rmSync(folder, { recursive: true, force: true })
  if (buildersRoot === undefined) delete process.env.CONTRAST_BUILDERS_ROOT
  else process.env.CONTRAST_BUILDERS_ROOT = buildersRoot
})

test('a Windows build’s paths stand as the tokens its cache keys hold, and read back as paths', () => {
  const paths = portablePaths(
    [
      ['C:\\work\\out', '<out>'],
      ['C:\\work\\repo', '<repo>'],
      ['', '<sdk>'],
    ],
    (path) => path,
  )
  expect(paths.tokenize('C:\\work\\repo\\native\\core\\layout.h')).toBe(
    '<repo>/native/core/layout.h',
  )
  expect(paths.tokenize('-IC:\\work\\out')).toBe('-I<out>')
  expect(paths.resolve('<repo>/native/core/layout.h')).toBe(
    'C:/work/repo/native/core/layout.h',
  )
  expect(paths.resolve('<out>')).toBe('C:/work/out')
  expect(paths.resolve('D:/sdk/include/stdio.h')).toBe('D:/sdk/include/stdio.h')
})

test('a root reached through a link stands as its token by either name, and reads back by its own', () => {
  const paths = portablePaths([['C:\\work\\out', '<out>']], (path) =>
    path === 'C:\\work\\out' ? 'D:\\real\\out' : path,
  )
  expect(paths.tokenize('D:\\real\\out\\imports.cpp')).toBe('<out>/imports.cpp')
  expect(paths.tokenize('C:\\work\\out\\imports.cpp')).toBe('<out>/imports.cpp')
  expect(paths.resolve('<out>/imports.cpp')).toBe('C:/work/out/imports.cpp')
  const posixPaths = portablePaths([['/work/out', '<out>']], () => '/real/out')
  expect(posixPaths.tokenize('/real/out/a.h /work/out/b.h')).toBe('<out>/a.h <out>/b.h')
})

function folder(name: string) {
  const path = mkdtempSync(join(tmpdir(), `peach-objects-${name}-`))
  folders.push(path)
  return path
}

test('an unchanged source compiles once, the next build reusing its object, and a changed header compiles it again', async () => {
  process.env.CONTRAST_BUILDERS_ROOT = folder('builders')
  const repo = folder('repo')
  const output = folder('out')
  mkdirSync(join(repo, 'native'))
  const source = join(repo, 'native', 'layout.cpp')
  const header = join(repo, 'native', 'layout.h')
  writeFileSync(source, '#include "layout.h"\n')
  writeFileSync(header, 'int layout();\n')
  const runs: string[][] = []
  // each build reads a file's content once, so each build is a compiler of its own
  const build = () =>
    createObjectCompiler({
      output,
      repo,
      compiler: 'clang++',
      version: 'clang version 19.1.0',
      mode: 'native',
      // a compiler writes the object and its make-format dependency file, a path's spaces escaped
      run: async (_command, args) => {
        runs.push(args)
        const object = args[args.indexOf('-o') + 1]!
        const dependencies = args[args.indexOf('-MF') + 1]!
        writeFileSync(object, Buffer.from('7f454c4602010100', 'hex'))
        const escape = (path: string) => path.replaceAll(' ', '\\ ')
        writeFileSync(
          dependencies,
          `${escape(object)}: ${escape(source)} ${escape(header)}\n`,
        )
      },
    })
  const object = join(output, 'layout.o')
  expect(await build()(source, object, ['-I' + repo], [])).toBe(true)
  expect(await build()(source, object, ['-I' + repo], [])).toBe(false)
  expect(runs).toHaveLength(1)
  writeFileSync(header, 'int layout(int);\n')
  expect(await build()(source, object, ['-I' + repo], [])).toBe(true)
  expect(runs).toHaveLength(2)
})
