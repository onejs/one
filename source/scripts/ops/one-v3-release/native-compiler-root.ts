import { dirname, join } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import {
  engineInputJavaScriptPath,
  packedEngineInputDirectory,
} from '@one/native-engine/app-input'

const root = dirname(dirname(fileURLToPath(import.meta.url)))
const sourceEngine = 'packages/peach-engine/'
export const packedEngineInputs = 'packages/' + packedEngineInputDirectory + '/'

export function isEngineSourcePath(path: string) {
  return ('/' + path).includes('/' + sourceEngine)
}

export function packedCompilerPath(path: string) {
  if (path + '/' === sourceEngine) return packedEngineInputs.slice(0, -1)
  return path.startsWith(sourceEngine)
    ? packedEngineInputs + engineInputJavaScriptPath(path.slice(sourceEngine.length))
    : path
}

// injected into the bundled compiler to locate its app graph inputs from any install
export function nativeCompilerPath(path: string) {
  return join(root, packedCompilerPath(path)).replaceAll('\\', '/')
}

export function nativeCompilerURL(path: string) {
  return pathToFileURL(nativeCompilerPath(path)).href
}
