import { observeStyleViewport, styleViewport } from '@one/runtime/native/style-viewport'
import { useSyncExternalStore } from 'react'
import { DomView } from '../web/DomView'
import { createReservedRegionsProvider } from './ReservedRegions.tsx'
import type { SizeClass } from './types'

export {
  useRegions as useReservedRegions,
  useReady as useReservedRegionsReady,
  useSegments as useWindowSegments,
  useSpanning,
} from './reservedRegionsContext'

export const ReservedRegions = Object.freeze({
  Provider: createReservedRegionsProvider(DomView),
})

const sizeClasses: Readonly<
  Record<'compact' | 'regular', Record<'compact' | 'regular', SizeClass>>
> = {
  compact: {
    compact: { horizontal: 'compact', vertical: 'compact' },
    regular: { horizontal: 'compact', vertical: 'regular' },
  },
  regular: {
    compact: { horizontal: 'regular', vertical: 'compact' },
    regular: { horizontal: 'regular', vertical: 'regular' },
  },
}

function readSizeClass(): SizeClass {
  const { width, height } = styleViewport()
  return sizeClasses[width < 600 ? 'compact' : 'regular'][
    height < 480 ? 'compact' : 'regular'
  ]
}

export async function getSizeClass(): Promise<SizeClass> {
  return readSizeClass()
}

export function useSizeClass(): SizeClass {
  return useSyncExternalStore(observeStyleViewport, readSizeClass)
}
