import { execFileSync, type ExecFileSyncOptions } from 'node:child_process'
import { copyFileSync, mkdirSync } from 'node:fs'
import { availableParallelism } from 'node:os'
import { join } from 'node:path'

// emscripten's bundled node cannot load the shell bundler's typescript preload.
export function nativeBuildOptions(): ExecFileSyncOptions {
  return { stdio: ['ignore', 2, 2], env: { ...process.env, NODE_OPTIONS: undefined } }
}

export type GameLibrary = {
  /** its folder here, and the name of its browser module */
  name: 'physics' | 'ktx2'
  framework: string
  /** the one function its framework exports */
  entry: string
  archives: readonly string[]
  inputs: readonly string[]
  build(directory: string, configure: readonly string[]): void
}

function library(
  value: Omit<GameLibrary, 'inputs' | 'build'>,
  sources: readonly string[],
): GameLibrary {
  const source = join(import.meta.dirname, value.name)
  const files = ['CMakeLists.txt', 'jsc.cpp', ...sources]
  return {
    ...value,
    inputs: [import.meta.filename, ...files.map((file) => join(source, file))],
    build(directory, configure) {
      // cmake binds its cache to this path, even when another worktree resumes the build.
      const staged = join(directory, 'source')
      mkdirSync(staged, { recursive: true })
      for (const file of files) copyFileSync(join(source, file), join(staged, file))
      const options = nativeBuildOptions()
      execFileSync(
        'cmake',
        [
          '-B',
          directory,
          '-S',
          staged,
          '-G',
          'Ninja',
          '-DCMAKE_BUILD_TYPE=Release',
          ...configure,
        ],
        options,
      )
      const slots = Math.min(
        6,
        Number(process.env.TM_EXEC_CPU_CORES) || availableParallelism(),
      )
      execFileSync('cmake', ['--build', directory, '--parallel', String(slots)], options)
    },
  }
}

// the C++ that only some games load, each on its own so the others never carry it
export const physics = library(
  {
    name: 'physics',
    framework: 'OnePhysics',
    entry: 'one_game_create_physics',
    archives: ['libOnePhysics.a', '_deps/jolt-build/libJolt.a'],
  },
  ['physics.h', 'physics.cpp'],
)
export const ktx2 = library(
  {
    name: 'ktx2',
    framework: 'OneKtx2',
    entry: 'one_game_transcode_ktx2',
    archives: ['libOneKtx2.a'],
  },
  ['ktx2.h', 'ktx2.cpp'],
)
