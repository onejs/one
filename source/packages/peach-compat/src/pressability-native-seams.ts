import { dirname, resolve } from 'node:path'
import { posixSeparators } from '@one/host-paths'

// upstream JS keeps its relative imports; only native host dependencies redirect.
export function resolvePressabilityNativeSeam(
  source: string,
  importer: string,
): string | null {
  const from = posixSeparators(importer)
  if (!source.startsWith('.') || !from.includes('/react-native/')) return null
  const target = posixSeparators(resolve(dirname(from), source)).replace(/\.js$/, '')
  const seams: Record<string, string> = {
    '/Libraries/ReactNative/UIManager':
      "export { UIManager as default } from '@peach/compat/rn-upstream-seams';",
    '/Libraries/Utilities/Platform':
      "export { Platform as default } from '@peach/compat/rn-upstream-seams';",
    '/Libraries/Utilities/PixelRatio':
      "export { PixelRatio as default } from '@peach/compat/rn-upstream-seams';",
    '/Libraries/TurboModule/TurboModuleRegistry':
      "export { getTurboNativeModule as get, getEnforcing } from '@peach/compat/rn-upstream-seams';",
    '/Libraries/ReactNative/RendererProxy':
      "export { dispatchCommand } from '@peach/compat/rn-upstream-seams';",
    '/Libraries/BatchedBridge/BatchedBridge':
      "export { BatchedBridge as default } from '@peach/compat/rn-upstream-seams';",
    '/Libraries/StyleSheet/normalizeColor':
      "export { normalizeColor as default } from '@peach/compat/rn-upstream-seams';",
    '/Libraries/Components/View/View': 'export default null;',
  }
  for (const [suffix, contents] of Object.entries(seams)) {
    if (target.endsWith('/react-native' + suffix)) return contents
  }
  return null
}

export function pressabilityTimerImports(id: string): string {
  return posixSeparators(id)
    .split('?')[0]
    ?.endsWith('/react-native/Libraries/Pressability/Pressability.js')
    ? "import { setTimeout, clearTimeout } from '@peach/compat/rn-upstream-seams';\n"
    : ''
}
