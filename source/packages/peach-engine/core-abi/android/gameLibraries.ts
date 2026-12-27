import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { copyFileSync, mkdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { posixSeparators } from '@one/bundler/host-paths'
import { hashFileBytes } from '../build/file-hash'
import { storedModule } from '../build/store'
import { nativeBuildJobs } from '../closure/objectCompiler'
import { androidABI, type AndroidRuntimeTarget } from './runtime'
import { androidClang } from './sdk'
import type { GameLibrary } from '../world/libraries'

// a game library as the shared library the host opens when a game first uses it. it takes
// JavaScriptCore from the engine the app already loaded.
export async function androidGameLibrary(
  { name, framework, entry, archives, inputs, build }: GameLibrary,
  {
    target,
    ndk,
    engine,
    output,
  }: { target: AndroidRuntimeTarget; ndk: string; engine: string; output: string },
) {
  const clang = androidClang(ndk, target)
  const file = `lib${framework}.so`
  const headers = posixSeparators(join(engine, 'jsc'))
  const configure = [
    '-DCMAKE_TOOLCHAIN_FILE=' +
      posixSeparators(join(ndk, 'build/cmake/android.toolchain.cmake')),
    '-DANDROID_ABI=' + androidABI(target),
    '-DANDROID_PLATFORM=29',
    '-DANDROID_STL=c++_static',
    '-DCMAKE_CXX_FLAGS=-I' + headers,
  ]
  const hash = createHash('sha256')
    .update(JSON.stringify(configure))
    .update(execFileSync(clang.cxx, [clang.target, '--version'], { windowsHide: true }))
  for (const path of [import.meta.filename, ...inputs]) hashFileBytes(hash, path)
  const { shared } = await storedModule(
    `one-${name}-${target}`,
    hash.digest('hex').slice(0, 16),
    ['shared'],
    async (directory) => {
      build(directory, configure)
      const exports = join(directory, 'exports.map')
      writeFileSync(exports, `{ global: ${entry}; local: *; };\n`)
      const linked = join(directory, file)
      execFileSync(
        clang.cxx,
        [
          clang.target,
          '-shared',
          '-Oz',
          '-static-libstdc++',
          '-Wl,--no-undefined',
          '-Wl,--threads=' + nativeBuildJobs(),
          '-Wl,--gc-sections',
          '-Wl,--build-id=sha1',
          '-Wl,--pack-dyn-relocs=android+relr',
          '-Wl,-z,max-page-size=16384',
          '-Wl,--undefined=' + entry,
          '-Wl,--version-script=' + exports,
          '-Wl,-soname,' + file,
          ...archives.map((archive) => join(directory, archive)),
          join(engine, 'libbun.so'),
          '-o',
          linked,
        ],
        { stdio: ['ignore', 2, 2], windowsHide: true },
      )
      return { shared: [linked] }
    },
  )
  mkdirSync(output, { recursive: true })
  const path = join(output, file)
  copyFileSync(shared[0]!, path)
  return path
}
