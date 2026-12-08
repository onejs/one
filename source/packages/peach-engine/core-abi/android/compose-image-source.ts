import resolveAssetSource from 'react-native/Libraries/Image/resolveAssetSource'
import type { ComposeImageSource } from '../../../one-v3/src/platform/composeTypes'
export function composeImageUri(source: ComposeImageSource) {
  if (typeof source !== 'number') return typeof source === 'string' ? source : source.uri
  const resolved = resolveAssetSource(source)
  return resolved && 'uri' in resolved ? resolved.uri : resolved?.[0]?.uri
}
