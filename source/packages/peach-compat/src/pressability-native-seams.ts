import { dirname, resolve } from 'node:path'

// upstream JS keeps its relative imports; only native host dependencies redirect.
export function resolvePressabilityNativeSeam(
  source: string,
  importer: string,
): string | null {
  if (!source.startsWith('.') || !importer.includes('/react-native/')) return null
  const target = resolve(dirname(importer), source)
    .replace(/\\/g, '/')
    .replace(/\.js$/, '')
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
  return id
    .split('?')[0]
    ?.endsWith('/react-native/Libraries/Pressability/Pressability.js')
    ? "import { setTimeout, clearTimeout } from '@peach/compat/rn-upstream-seams';\n"
    : ''
}
