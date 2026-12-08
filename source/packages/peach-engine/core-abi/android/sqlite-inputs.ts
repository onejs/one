import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { readFileSync, readdirSync } from 'node:fs'
import { createRequire } from 'node:module'
import { basename, dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { hashTree, storedModule } from '../build/store'
import { compileAndroidObjects } from './compile-objects'

export async function androidSQLiteInputs(app: string, compiler: string) {
  const require = createRequire(resolve(app, 'package.json'))
  const sqlite = join(
    dirname(require.resolve('@op-engineering/op-sqlite/package.json')),
    'cpp',
  )
  const react = join(dirname(require.resolve('react-native/package.json')), 'ReactCommon')
  const includes = [
    '-I' + sqlite,
    '-I' + react,
    '-I' + join(react, 'jsi'),
    '-I' + join(react, 'callinvoker'),
  ]
  const c = compiler.slice(0, -2)
  const flags = ['-fPIC', '-O2']
  const cpp = readdirSync(sqlite)
    .filter((name) => name.endsWith('.cpp'))
    .sort()
    .map((name) => join(sqlite, name))
  const key = createHash('sha256')
    .update(compiler)
    .update(execFileSync(compiler, ['--version']))
    .update(JSON.stringify(flags))
    .update(readFileSync(fileURLToPath(import.meta.url)))
  for (const directory of [
    sqlite,
    join(react, 'jsi'),
    join(react, 'callinvoker'),
    join(react, 'react/cxxstableapi'),
  ])
    hashTree(key, directory)
  const build = await storedModule(
    'android-op-sqlite',
    key.digest('hex'),
    ['objects'],
    async (cache) => {
      const objects = cpp.map((source) => join(cache, basename(source) + '.o'))
      const engine = join(cache, 'sqlite3.c.o')
      await compileAndroidObjects([
        ...cpp.map((source, index) => ({
          compiler,
          args: ['-std=c++23', ...flags, ...includes, '-c', source, '-o', objects[index]],
        })),
        {
          compiler: c,
          args: [...flags, ...includes, '-c', join(sqlite, 'sqlite3.c'), '-o', engine],
        },
      ])
      return { objects: [...objects, engine] }
    },
  )
  const engine = join(build.directory, 'sqlite3.c.o')
  return {
    inputs: [
      '-DPEACH_ANDROID_SQLITE',
      ...includes,
      ...build.objects.filter((file) => file !== engine),
    ],
    includeDir: sqlite,
    engine,
  }
}
