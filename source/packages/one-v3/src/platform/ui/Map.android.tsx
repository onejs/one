import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { useLayoutEffect, useRef } from 'react'
import { callAndroidServiceSync } from '../androidService'
import { resolveNativeMapModel } from './mapValidation'
import type { MapProps } from './mapTypes'

let available: boolean | undefined

// UI.Map on the Google Maps SDK. the SDK and its key come with
// native.app.android.googleMapsApiKey; without it the map is unavailable.
function mapsAvailable(): boolean {
  if (available === undefined)
    available = callAndroidServiceSync<boolean>('Location', 'mapsAvailable')
  return available
}

export function Map({
  cameraPosition,
  markers,
  polylines,
  polygons,
  circles,
  onCameraMove,
  onMarkerClick,
  onMapClick,
  style,
  'data-testid': testID,
  'aria-label': accessibilityLabel,
}: MapProps) {
  if (!mapsAvailable())
    throw new Error('UI.Map on Android needs native.app.android.googleMapsApiKey')
  const model = resolveNativeMapModel({
    cameraPosition,
    markers,
    polylines,
    polygons,
    circles,
  })
  const markerModel = JSON.stringify(model.markers)
  const controller = useRef<{ send(spec: object): void }>(null)
  useLayoutEffect(() => {
    controller.current?.send(
      new ContainerRecord(ContainerKind.androidMap)
        .number(model.latitude)
        .number(model.longitude)
        .number(model.zoom)
        .string(markerModel)
        .string(model.overlays),
    )
  }, [model.latitude, model.longitude, model.zoom, markerModel, model.overlays])

  return (
    <NativeContainer
      style={style}
      testID={testID}
      accessibilityLabel={accessibilityLabel}
      kind="androidMap"
      controller={controller}
      onEvent={({ event, payload }) => {
        const { latitude, longitude, zoom, id } = payload
        if (event === 'onNativeUiMapCameraMove') {
          if (typeof latitude === 'number' && typeof longitude === 'number')
            onCameraMove?.({
              coordinates: { latitude, longitude },
              zoom: typeof zoom === 'number' ? zoom : model.zoom,
            })
        } else if (event === 'onNativeUiMapMarkerClick') {
          const marker = (markers ?? []).find((item) => item.id === id)
          if (marker) onMarkerClick?.(marker)
        } else if (event === 'onNativeUiMapClick') {
          if (typeof latitude === 'number' && typeof longitude === 'number')
            onMapClick?.({ coordinates: { latitude, longitude } })
        }
      }}
    />
  )
}

export type {
  CameraPosition,
  Coordinates,
  MapCircle,
  MapMarker,
  MapPolygon,
  MapPolyline,
  MapProps,
} from './mapTypes'
