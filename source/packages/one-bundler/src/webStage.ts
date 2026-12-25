import { existsSync } from 'node:fs'
import { join } from '@one/host-paths/path'

export const stageRuntimeDirectory = '.one/stage'
// the packed one package's copy of its server-side runtime for one export
export const exportRuntimeDirectory = 'export-runtime'
export const stageRuntimeFiles = [
  'runtime.cjs',
  'runtime.dev.cjs',
  'abi.wasm',
  'font.ttf',
  'font-license.txt',
]

export function resolveStageRuntime(directory: string, development = false) {
  const missing = stageRuntimeFiles.filter((name) => !existsSync(join(directory, name)))
  if (missing.length)
    throw new Error(
      `Stage runtime is missing ${missing.join(', ')}. Install the local Stage companion in ${directory}.`,
    )
  return {
    worker: join(directory, development ? 'runtime.dev.cjs' : 'runtime.cjs'),
    wasm: join(directory, 'abi.wasm'),
    font: join(directory, 'font.ttf'),
  }
}
