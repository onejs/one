declare module 'react-native/Libraries/Image/ImageUtils' {
  import type { ImageResizeMode } from 'react-native'
  export function convertObjectFitToResizeMode(
    objectFit?: string | null,
  ): ImageResizeMode | undefined
}

declare module 'react-native/Libraries/Image/resolveAssetSource' {
  export type ResolvedAssetSource = {
    __packager_asset?: boolean
    width?: number
    height?: number
    uri: string
    scale?: number
  }
  interface ResolveAssetSource {
    (
      source?: unknown,
    ): ResolvedAssetSource | readonly ResolvedAssetSource[] | null | undefined
    pickScale(scales: readonly number[], deviceScale?: number): number
    setCustomSourceTransformer(transformer: (resolver: unknown) => unknown): void
    addCustomSourceTransformer(transformer: (resolver: unknown) => unknown): void
  }
  const resolveAssetSource: ResolveAssetSource
  export default resolveAssetSource
}
