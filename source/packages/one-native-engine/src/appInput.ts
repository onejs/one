import { resolve } from '@one/bundler/host-paths'

export const packedEngineInputDirectory = 'native-app-inputs'

export function engineInputJavaScriptPath(path: string) {
  return path.replace(/\.(mts|cts|tsx?)$/, (_, extension: string) =>
    extension === 'mts' ? '.mjs' : extension === 'cts' ? '.cjs' : '.js',
  )
}

export function oneRuntimeInput(file: string) {
  return nativeAppInput(resolve(import.meta.dirname, '../../one-runtime/src', file))
}

// a packed compiler relocates engine sources there as JavaScript; a repo has no such directory.
// resolved per call: the packed compiler's path locator imports this module while it initializes
export function nativeAppInput(path: string) {
  const packedEngineInputs = resolve(
    import.meta.dirname,
    '../..',
    packedEngineInputDirectory,
  )
  return path.startsWith(packedEngineInputs + '/')
    ? engineInputJavaScriptPath(path)
    : path
}
