---
title: Location
description: Ask for location permission, read the device's position once or continuously, and turn addresses into coordinates
---

`One.Location` reads where the device is. It asks for permission, gets one
position or a stream of them, keeps tracking in the background when you
opt in, and converts between addresses and coordinates.

On iOS it uses Core Location; on Android, the platform `LocationManager`
and its fused provider, with no Google Play services library; on web, the
Geolocation API. On macOS every call rejects (or throws, for
`watchPosition`) with "unavailable on macOS", and the status reads
`denied`. Linux has no implementation: `One.Location` is missing there.

For alerts when people enter or leave an area, use
[Geofencing](geofencing.md), which shares this permission.

## Usage

Put the sentence people see in the permission prompt in your app config:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'MyApp' },
  native: {
    app: {
      location: { whenInUse: 'Show places near you.' },
    },
  },
} satisfies OneProjectOptions
```

Then ask from a tap and read the position:

```tsx
import { One } from 'one'

async function findNearby(search: (latitude: number, longitude: number) => Promise<void>) {
  const status = await One.Location.requestWhenInUsePermission()
  if (status !== 'whenInUse' && status !== 'always') return false
  const { latitude, longitude } = await One.Location.getCurrentPosition()
  await search(latitude, longitude)
  return true
}
```

## How it works

**Permission.** `getPermissionStatus` reads the current status at once,
with no prompt. `requestWhenInUsePermission` shows the system prompt only
when nothing has been decided, and resolves the status that results;
otherwise it resolves the existing status straight away. Prompts need the
app in the foreground, so call it from a tap rather than at launch.

**One position.** `getCurrentPosition` asks Core Location for a single
fix. When a watch is already running and has a fix from the last 30
seconds, it returns that fix at once.

**Watching.** `watchPosition` streams positions until you call the function
it returns. All watches share one stream of updates from the platform, at
full accuracy with no distance filter, which stops when the last watch is
removed.

**Errors in a watch.** A watch never throws. If permission is missing or
removed, the error callback receives `E_LOCATION_PERMISSION`; on iOS the watch then
ends, while on web it stays registered until you call its stop function.
Other failures, such as location services being switched off, send
`E_LOCATION_UNAVAILABLE` and keep the watch, which resumes when a fix is
possible again.

**Background.** `watchPosition(onPosition, onError, { background: true })`
keeps updates coming while another app is in front. It turns on
background updates and the blue location indicator in the status bar,
and needs `location.background: true` in the config, which adds the
background location mode.

**Geocoding.** `geocodeAddress` turns text into places, and
`reverseGeocode` turns a coordinate into places, both through Apple's
`CLGeocoder`. Neither needs location permission, because you supply the
address or coordinate.

**Android.** Android lets people decline a prompt and be asked again, so
the status stays `notDetermined` while Android would still show it, and
reads `denied` once it would not. `requestAlwaysAuthorization` asks for
the foreground grant first, then for "Allow all the time", which Android
offers on its settings page; it needs `location.alwaysAndWhenInUse` or
`location.background`, which add the background location permission. A
background watch runs a location foreground service, which shows a
notification while it lasts. Geocoding uses the platform `Geocoder`.

**Web.** Positions come from `navigator.geolocation` with high accuracy, a
30 second cache, and a 10 second timeout. `requestWhenInUsePermission` asks
for a position, which is what makes the browser prompt.
`requestAlwaysAuthorization` resolves `denied`, geocoding resolves an
empty list, and a background watch sends `E_LOCATION_UNAVAILABLE`.

## API reference

| Function | Returns |
| --- | --- |
| `getPermissionStatus()` | The status, at once |
| `requestWhenInUsePermission()` | A promise of the status |
| `requestAlwaysAuthorization()` | A promise of the status |
| `getCurrentPosition()` | A promise of one position |
| `watchPosition(onPosition, onError, options?)` | A function that stops it |
| `geocodeAddress(address)` | A promise of places |
| `reverseGeocode(latitude, longitude)` | A promise of places |

The status is `notDetermined`, `restricted`, `denied`, `whenInUse`, or
`always`.

<PropsTable
  title="LocationPosition"
  source="specs/OneLocation.nitro.ts#LocationPosition"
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
    },
    {
      "name": "accuracy",
      "type": "number",
      "description": "Horizontal accuracy radius in meters."
    },
    {
      "name": "altitude",
      "type": "number",
      "description": "Meters above sea level, or 0 when unknown."
    },
    {
      "name": "altitudeAccuracy",
      "type": "number",
      "description": "Vertical accuracy in meters, or -1."
    },
    {
      "name": "course",
      "type": "number",
      "description": "Heading in degrees from north, or -1."
    },
    {
      "name": "speed",
      "type": "number",
      "description": "Meters per second, or -1."
    },
    {
      "name": "timestamp",
      "type": "number",
      "description": "When the fix was taken, in Unix milliseconds."
    }
  ]}
/>

<PropsTable
  title="LocationPlace"
  source="specs/OneLocation.nitro.ts#LocationPlace"
  data={[
    {
      "name": "latitude",
      "type": "number",
      "description": "The place coordinate."
    },
    {
      "name": "longitude",
      "type": "number",
      "description": "The place coordinate."
    },
    {
      "name": "name",
      "type": "string | undefined",
      "description": "A name for the place."
    },
    {
      "name": "street",
      "type": "string | undefined",
      "description": "The street name."
    },
    {
      "name": "houseNumber",
      "type": "string | undefined",
      "description": "The number on the street."
    },
    {
      "name": "city",
      "type": "string | undefined",
      "description": "The city or town."
    },
    {
      "name": "region",
      "type": "string | undefined",
      "description": "The state or province."
    },
    {
      "name": "postalCode",
      "type": "string | undefined",
      "description": "The postal code."
    },
    {
      "name": "country",
      "type": "string | undefined",
      "description": "The country name."
    },
    {
      "name": "isoCountryCode",
      "type": "string | undefined",
      "description": "The two-letter country code."
    }
  ]}
/>

Failures are a `One.Error` with a `code`. Missing permission is
`One.Location.PermissionError` and no fix is `One.Location.UnavailableError`:

| Code | Means |
| --- | --- |
| `E_LOCATION_MANIFEST` | A usage string is missing from the config |
| `E_LOCATION_BACKGROUND` | Asked while the app was not in front |
| `E_LOCATION_PERMISSION` | Permission is missing or was removed |
| `E_LOCATION_UNAVAILABLE` | No fix, or location services are off |
| `E_LOCATION_GEOCODE` | The geocoder failed |

## Platform differences

| | iOS | Web |
| --- | --- | --- |
| Source | Core Location | Browser Geolocation API |
| Reuses a fix under 30 s | During a watch | Yes |
| One fix gives up | When Core Location does | After 10 s |
| Background | Status bar indicator | `E_LOCATION_UNAVAILABLE` |
| Geocoding | `CLGeocoder` | Empty list |
| `restricted` status | Yes | Never |

## Limits and gotchas

- **Always must be the first request.** `requestAlwaysAuthorization`
  prompts only when nothing has been decided. Once people chose While
  Using, it resolves `whenInUse`, and they upgrade in Settings. It needs
  `location.alwaysAndWhenInUse` in the config.
- **Start background watches in the foreground.** Starting one while the app
  is in the background sends `E_LOCATION_BACKGROUND`, and without
  `location.background` it sends `E_LOCATION_MANIFEST`. After a relaunch,
  start the watch again yourself.
- **Stop watches you no longer need.** A watch keeps GPS running at full
  accuracy, which drains the battery quickly, most of all in the background.
- **Check accuracy before trusting a fix.** An indoor or network fix can be
  off by hundreds of meters. Compare `accuracy` with what your feature needs.
- **Geocoding is rate limited.** Apple throttles apps that geocode often, so
  geocode on a submit or a pause in typing, not on every keystroke.
- **Web needs a secure page.** Browsers allow geolocation only over HTTPS
  and ask per site; the status reads `notDetermined` until the browser
  answers a permission query.

## Examples

### Show a live distance

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function distanceMeters(a: { latitude: number; longitude: number }, b: { latitude: number; longitude: number }) {
  const toRadians = (degrees: number) => (degrees * Math.PI) / 180
  const dLat = toRadians(b.latitude - a.latitude)
  const dLon = toRadians(b.longitude - a.longitude)
  const h = Math.sin(dLat / 2) ** 2 + Math.cos(toRadians(a.latitude)) * Math.cos(toRadians(b.latitude)) * Math.sin(dLon / 2) ** 2
  return 2 * 6371000 * Math.asin(Math.sqrt(h))
}

function DistanceTo({ target }: { target: { latitude: number; longitude: number } }) {
  const [meters, setMeters] = useState<number | null>(null)
  const [problem, setProblem] = useState<string | null>(null)
  useEffect(() => {
    return One.Location.watchPosition(
      (position) => {
        setProblem(null)
        setMeters(distanceMeters(position, target))
      },
      (error) => setProblem(error instanceof One.Location.PermissionError ? 'Location is off' : 'Searching…')
    )
  }, [target])
  if (problem) return <span>{problem}</span>
  return <span>{meters === null ? 'Locating…' : `${Math.round(meters)} m away`}</span>
}
```

Returning the stop function from the effect ends the watch when the screen
unmounts, and a temporary outage shows as searching rather than an error.

### Track a run in the background

```tsx
import { One } from 'one'

type Point = { latitude: number; longitude: number; timestamp: number }

function startRun(onPoint: (point: Point) => void, onLost: (code: string) => void) {
  return One.Location.watchPosition(
    ({ latitude, longitude, timestamp, accuracy }) => {
      if (accuracy <= 30) onPoint({ latitude, longitude, timestamp })
    },
    (error) => onLost(error.code),
    { background: true }
  )
}
```

Set `location: { whenInUse: '…', background: true }` in the config first.
Dropping fixes worse than 30 meters keeps the route from zigzagging when the
signal is weak. Call the returned function when the run ends.

### Show the street for a coordinate

```tsx
import { One } from 'one'

async function describe(latitude: number, longitude: number) {
  const [place] = await One.Location.reverseGeocode(latitude, longitude)
  if (!place) return 'Unknown place'
  const street = [place.houseNumber, place.street].filter(Boolean).join(' ')
  return [street || place.name, place.city].filter(Boolean).join(', ')
}
```

Every address field is optional, so the function builds the label from
whatever came back and falls back to the place name.
