import { execFileSync, type ExecFileSyncOptions } from 'node:child_process'
import { copyFileSync, mkdirSync } from 'node:fs'
import { availableParallelism } from 'node:os'
import { join } from 'node:path'

const source = import.meta.dirname
const sourceFiles = ['CMakeLists.txt', 'physics.h', 'physics.cpp', 'jsc.cpp']
export const physicsInputs = [...sourceFiles, 'build.ts'].map((file) =>
  join(source, file),
)

export function buildPhysics(directory: string, configure: string[]) {
  // cmake binds its cache to this path, even when another worktree resumes the build.
  const staged = join(directory, 'source')
  mkdirSync(staged, { recursive: true })
  for (const file of sourceFiles) copyFileSync(join(source, file), join(staged, file))
  const options: ExecFileSyncOptions = { stdio: ['ignore', 2, 2], windowsHide: true }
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
}
