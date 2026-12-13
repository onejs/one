---
title: Map
description: A MapKit map on iOS with markers, lines, shapes and circles as props
---

<NativeHero
  src="/native/map.webp"
  alt="UI.Map on iOS: MapKit with markers, a walking route, and a radius over San Francisco"
/>

`UI.Map` shows a map with markers, lines, shapes and circles that you
describe as props. On iOS it is the SwiftUI `Map` from MapKit. On Android
it is the Google Maps SDK, which needs your own key in
`native.app.android.googleMapsApiKey` (see [Android builds](../guides-android-native.md#google-maps));
without one, rendering `UI.Map` throws. On web it renders nothing, so
draw a web map with a library there. macOS and Linux have no
implementation: `UI.Map` is missing there.

For place search and directions, use [Map Services](map-services.md). For
MapKit features beyond this API, such as Look Around, use `iOS.Map`.

## Usage

```tsx
import * as UI from 'one/ui'

const ferry = { latitude: 37.7955, longitude: -122.3937 }

function FerryMap() {
  return (
    <UI.Map
      style={{ flex: 1 }}
      cameraPosition={{ coordinates: ferry, zoom: 14 }}
      markers={[{ id: 'ferry', coordinates: ferry, title: 'Ferry Building' }]}
    />
  )
}
```

`cameraPosition` sets where the map starts. People pan and zoom freely
after that, and the camera moves again only when you pass a different
value. iOS needs no API key.

## How it works

**Validation.** Props are checked before they reach native code.
Coordinates out of range, colors that are not `#rrggbb` or `#rrggbbaa`,
negative widths, circles without a positive radius, lines or shapes with
no coordinates, and duplicate ids within one array all throw during
render, naming the bad value. Without `cameraPosition` the map opens on
San Francisco at zoom 12.

**Zoom.** `zoom` uses Google's scale: each step doubles the scale, and
the whole world is 256 points wide at zoom 0. MapKit has no zoom level,
so One converts: at zoom z, a view w points wide shows
360 ÷ 2^z × w ÷ 256 degrees of longitude, and the latitude span follows
the view's aspect ratio. The camera reported to `onCameraMove` uses the
same formula backward, so passing a reported zoom back lands on the same
view.

**Camera.** The map remembers the last camera you gave it. A render with
the same center and zoom leaves the camera where the person put it; only
a new value moves it. A change in the view's width applies the camera
again, because the span depends on it.

**Events.** `onCameraMove` fires once when a pan or zoom ends. A marker
tap reports the marker object from your props, matched by id. A tap
within 24 points of a pin belongs to the pin and never also fires
`onMapClick`.

## API reference

Every prop is optional.

<PropsTable
  title="Props"
  source="ui/mapTypes.ts#MapProps"
  data={[
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "Sizes the map."
    },
    {
      "name": "data-testid",
      "type": "string",
      "description": "Test identifier for the native view."
    },
    {
      "name": "aria-label",
      "type": "string",
      "description": "Label read by screen readers."
    },
    {
      "name": "cameraPosition",
      "type": "CameraPosition",
      "description": "Center and Google zoom. Applied on mount and whenever the value changes."
    },
    {
      "name": "markers",
      "type": "readonly MapMarker[]",
      "description": "Pins. Ids must be unique."
    },
    {
      "name": "polylines",
      "type": "readonly MapPolyline[]",
      "description": "Open lines through coordinates."
    },
    {
      "name": "polygons",
      "type": "readonly MapPolygon[]",
      "description": "Closed, filled shapes."
    },
    {
      "name": "circles",
      "type": "readonly MapCircle[]",
      "description": "Filled circles with a radius in meters."
    }
  ]}
/>

<PropsTable
  title="Events"
  source="ui/mapTypes.ts#MapProps"
  data={[
    {
      "name": "onCameraMove",
      "type": "(event: { coordinates: Coordinates; zoom: number }) => void",
      "description": "Once when a pan or zoom gesture ends, with the new camera."
    },
    {
      "name": "onMarkerClick",
      "type": "(marker: MapMarker) => void",
      "description": "A marker was tapped. Receives the marker object from props, matched by id."
    },
    {
      "name": "onMapClick",
      "type": "(event: { coordinates: Coordinates }) => void",
      "description": "The map was tapped away from a marker. Marker taps never also fire this."
    }
  ]}
/>

### Shapes

<PropsTable
  title="CameraPosition"
  source="ui/mapTypes.ts#CameraPosition"
  data={[
    {
      "name": "coordinates",
      "type": "Coordinates",
      "description": "The center."
    },
    {
      "name": "zoom",
      "type": "number",
      "description": "Zoom on Google's scale (see How it works)."
    }
  ]}
/>

<PropsTable
  title="Coordinates"
  source="ui/mapTypes.ts#Coordinates"
  data={[
    {
      "name": "latitude",
      "type": "number",
      "description": "Degrees north."
    },
    {
      "name": "longitude",
      "type": "number",
      "description": "Degrees east."
    }
  ]}
/>

<PropsTable
  title="MapMarker"
  source="ui/mapTypes.ts#MapMarker"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "Unique among markers."
    },
    {
      "name": "coordinates",
      "type": "Coordinates",
      "description": "Where the pin sits."
    },
    {
      "name": "title",
      "type": "string",
      "description": "Shown with the pin."
    },
    {
      "name": "tintColor",
      "type": "string",
      "description": "Pin color."
    }
  ]}
/>

<PropsTable
  title="MapPolyline"
  source="ui/mapTypes.ts#MapPolyline"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "Unique among polylines."
    },
    {
      "name": "coordinates",
      "type": "readonly Coordinates[]",
      "description": "The points, in order."
    },
    {
      "name": "color",
      "type": "string",
      "description": "Line color."
    },
    {
      "name": "width",
      "type": "number",
      "description": "Line width in points."
    }
  ]}
/>

<PropsTable
  title="MapPolygon"
  source="ui/mapTypes.ts#MapPolygon"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "Unique among polygons."
    },
    {
      "name": "coordinates",
      "type": "readonly Coordinates[]",
      "description": "The corners, in order."
    },
    {
      "name": "color",
      "type": "string",
      "description": "Fill color."
    },
    {
      "name": "lineColor",
      "type": "string",
      "description": "Outline color."
    },
    {
      "name": "lineWidth",
      "type": "number",
      "description": "Outline width in points."
    }
  ]}
/>

<PropsTable
  title="MapCircle"
  source="ui/mapTypes.ts#MapCircle"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "Unique among circles."
    },
    {
      "name": "center",
      "type": "Coordinates",
      "description": "The center."
    },
    {
      "name": "radius",
      "type": "number",
      "description": "Radius in meters."
    },
    {
      "name": "color",
      "type": "string",
      "description": "Fill color."
    },
    {
      "name": "lineColor",
      "type": "string",
      "description": "Outline color."
    },
    {
      "name": "lineWidth",
      "type": "number",
      "description": "Outline width in points."
    }
  ]}
/>

Unset colors and widths use MapKit's defaults: a red pin, black outlines
2 points wide, and no fill.

## Limits and gotchas

- **Never feed `onCameraMove` into `cameraPosition`.** Writing each
  gesture's end back into the prop applies the camera again and fights
  the next gesture. Keep the reported camera in a ref or separate state.
- **Keep camera values stable.** A new object with the same numbers does
  not move the camera, but a new number does, even a tiny one from math
  on each render.
- **Not in this API:** custom marker views and callouts, the user's
  location, map type and styling, tilt and bearing, gesture toggles, and
  moving the camera imperatively.

## Examples

### Draw a walking route

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'
import * as UI from 'one/ui'

const start = { latitude: 37.7955, longitude: -122.3937 }
const end = { latitude: 37.7786, longitude: -122.3893 }

function WalkingRoute() {
  const [path, setPath] = useState<{ latitude: number; longitude: number }[]>([])

  useEffect(() => {
    One.MapServices.directions(start, end, 'walking').then((route) => setPath(route.polyline), () => setPath([]))
  }, [])

  return (
    <UI.Map
      style={{ flex: 1 }}
      cameraPosition={{ coordinates: start, zoom: 14 }}
      markers={[
        { id: 'start', coordinates: start, title: 'Start', tintColor: '#34c759' },
        { id: 'end', coordinates: end, title: 'End' },
      ]}
      polylines={path.length ? [{ id: 'route', coordinates: path, color: '#007aff', width: 4 }] : []}
    />
  )
}
```

The route's polyline uses the map's coordinate shape, so it goes straight into
`polylines`. The constant camera means the route can arrive without moving the
map.

### Drop a pin where people tap

```tsx
import { useState } from 'react'
import * as UI from 'one/ui'

type Point = { latitude: number; longitude: number }
const city = { coordinates: { latitude: 37.7749, longitude: -122.4194 }, zoom: 12 }

function PinDropper() {
  const [pins, setPins] = useState<Point[]>([])
  return (
    <UI.Map
      style={{ flex: 1 }}
      cameraPosition={city}
      markers={pins.map((coordinates, index) => ({ id: String(index), coordinates }))}
      onMapClick={({ coordinates }) => setPins([...pins, coordinates])}
      onMarkerClick={(marker) => setPins(pins.filter((_, index) => String(index) !== marker.id))}
    />
  )
}
```

Taps on the map add a pin and taps on a pin remove it, since a pin tap never
also counts as a map tap. `city` lives at module scope, so adding pins never
moves the camera.

### Look Around on iOS

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function StreetLevel() {
  const [open, setOpen] = useState(false)
  return (
    <div style={{ flex: 1 }}>
      <iOS.Map
        latitude={37.7955}
        longitude={-122.3937}
        markers={[]}
        style={{ flex: 1 }}
        swiftStyle={{
          lookAroundViewer: {
            isPresented: { value: open, onChange: setOpen },
            latitude: 37.7934,
            longitude: -122.395,
          },
        }}
      />
      <button type="button" onClick={() => setOpen(true)}>Look Around</button>
    </div>
  )
}
```

MapKit's Look Around needs iOS 17 and a network connection. The viewer asks
MapKit for a scene at the coordinate; when there is none, or the request
fails, it calls `onChange(false)`, so `open` goes back to false and the
button works again.
