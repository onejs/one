import { composeSourceMaps } from '../../packages/one-bundler/src/sourceMap'
import { transformWorkletDirectives } from './worklet-directives'
import { transformReanimatedSource } from './worklet-kernels'

type Transformed = { contents: string; map: string }

// animation kernels first, then the classic worklet transform, both over Bun's syntax tree
export function transformNativeWorklet(
  source: string,
  path: string,
  map: string | undefined,
  kernels: boolean,
): Transformed | undefined {
  let result: Transformed | undefined
  const lowered = kernels ? transformReanimatedSource(source, path) : undefined
  if (lowered)
    result = { contents: lowered.contents, map: composeSourceMaps(lowered.map, map) }
  const contents = result?.contents ?? source
  if (!/['"]worklet['"]/.test(contents)) return result
  const worklets = transformWorkletDirectives(contents, path)
  if (!worklets) return result
  return {
    contents: worklets.contents,
    map: composeSourceMaps(worklets.map, result?.map ?? map),
  }
}
