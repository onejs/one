import { useState } from 'react'
import { useZoomLayer } from '../platform/zoom/layerSlot'
import type { ScreenEntry } from './Stack'

type Layer = { screen: ScreenEntry; closing: boolean }

// screens pushed with a zoom source grow out of it and shrink back into it on
// every host without a native zoom (uikit runs its own on ios). a screen still in
// the stack but no longer on top leaves at once: the stack renders it again.
export function ZoomLayers({
  screen,
  screens,
}: {
  screen: ScreenEntry | undefined
  screens: readonly ScreenEntry[]
}) {
  const [layers, setLayers] = useState<Layer[]>([])
  const open = screen?.zoom ? screen : undefined
  const stale = layers.some((layer) => !layer.closing && layer.screen.key !== open?.key)
  const missing = open && !layers.some((layer) => layer.screen.key === open.key)
  const ZoomLayer = useZoomLayer(!!open || layers.length > 0)
  if (stale || missing) {
    const next = layers.flatMap((layer) =>
      layer.closing || layer.screen.key === open?.key
        ? [layer]
        : screens.some(({ key }) => key === layer.screen.key)
          ? []
          : [{ ...layer, closing: true }],
    )
    setLayers(open && missing ? [...next, { screen: open, closing: false }] : next)
  }
  if (!ZoomLayer) return null
  return layers.map(({ screen: layer, closing }) => (
    <ZoomLayer
      key={layer.key}
      source={layer.zoom!}
      closing={closing}
      onClosed={() =>
        setLayers((current) =>
          current.filter((entry) => entry.screen.key !== layer.key || !entry.closing),
        )
      }
    >
      {(!closing && open?.key === layer.key ? open : layer).element}
    </ZoomLayer>
  ))
}
