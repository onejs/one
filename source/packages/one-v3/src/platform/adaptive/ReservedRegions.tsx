import { useCallback, useState } from 'react'
import {
  ReservedRegionsContext,
  type ReservedRegionsSnapshot,
} from './reservedRegionsContext'
import type { LayoutChangeEvent } from '../../style/nativeStyleTypes'
import type { WebViewProps } from '../viewAttributes'
import type { ReservedRegionsProviderProps } from './types'
import type { ComponentType } from 'react'

export function createReservedRegionsProvider(View: ComponentType<WebViewProps>) {
  return function Provider({
    children,
    onLayout,
    ...props
  }: ReservedRegionsProviderProps) {
    const [snapshot, setSnapshot] = useState<ReservedRegionsSnapshot>({
      regions: [],
      ready: true,
      bounds: null,
    })
    const onProviderLayout = useCallback(
      (event: LayoutChangeEvent) => {
        onLayout?.(event)
        const { width, height } = event.nativeEvent.layout
        setSnapshot((current) =>
          current.bounds?.width === width && current.bounds.height === height
            ? current
            : { ...current, bounds: { width, height } },
        )
      },
      [onLayout],
    )
    return (
      <ReservedRegionsContext.Provider value={snapshot}>
        <View {...props} onLayout={onProviderLayout}>
          {children}
        </View>
      </ReservedRegionsContext.Provider>
    )
  }
}
