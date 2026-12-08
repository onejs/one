import { createContext } from 'react'
import { normalizeBarColor, processBarColor } from './bar-color'
import type {
  BarImageSource,
  BarImageURISource,
} from '../../../one-v3/src/router/uikitStackTypes'
import type { BarImage } from './container-record'

function urlImage(source: string) {
  const density = /@(\d+(?:\.\d+)?)x\.[^./]+$/.exec(source)
  return { uri: source, scale: Number(density?.[1] ?? 1) }
}

export type BarAppearance = {
  resolveImage(
    source: Extract<BarImageSource, number> | BarImageURISource,
  ): { uri?: string; scale?: number } | null | undefined
  normalizeColor(value: unknown): number | undefined
  processColor(value: unknown): ReturnType<typeof processBarColor> | symbol | object
}

export const defaultBarAppearance: BarAppearance = {
  resolveImage: (source) =>
    typeof source === 'object' && 'uri' in source ? source : undefined,
  normalizeColor: normalizeBarColor,
  processColor: processBarColor,
}

export const BarAppearanceContext = createContext(defaultBarAppearance)

export function barImageSource(
  image: BarImageSource | undefined,
  resolveImage: BarAppearance['resolveImage'],
  renderingMode?: string,
): BarImage | undefined {
  const first = Array.isArray(image) ? image[0] : image
  if (first == null) return
  const source = typeof first === 'string' ? urlImage(first) : resolveImage(first)
  if (!source?.uri) return
  const { scale = 1 } = source
  return {
    type: 'image',
    name: source.uri,
    scale: scale > 0 && Number.isFinite(scale) ? scale : 1,
    renderingMode,
  }
}
