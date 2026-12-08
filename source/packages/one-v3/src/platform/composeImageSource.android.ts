import type { ComposeImageSource } from './composeTypes'

export function composeImageUri(source: ComposeImageSource) {
  if (typeof source === 'number')
    throw new Error('Compose Image expects a URL from the standalone asset compiler')
  return typeof source === 'string' ? source : source.uri
}
