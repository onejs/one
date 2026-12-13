---
title: "Map Services"
description: "Search places, autocomplete addresses and compute directions with MapKit on iOS."
---

`One.MapServices` searches for places, suggests completions as people
type, and computes directions, without a third-party map SDK. On iOS it
uses MapKit (`MKLocalSearch`, `MKLocalSearchCompleter`, `MKDirections`).
On Android, `search` is the platform `Geocoder` bounded to the region and
`directions` calls Google's Routes API with your own key from
`native.app.android.googleMapsApiKey`, rejecting `E_MAP_UNAVAILABLE`
without one; Android has no completion service, so `autocomplete`
resolves an empty array and `resolveSuggestion` rejects. On web, `search`
and `autocomplete` resolve empty arrays and the other two reject. On
macOS every method rejects. Linux has no implementation:
`One.MapServices` is missing there.

To show results on a map, see [Map](map.md).

## Usage

```ts fileName=lib/places.ts
import { One } from 'one'

type MapCoordinate = { latitude: number; longitude: number }

export async function findCoffee(center: MapCoordinate) {
  return One.MapServices.search('coffee', center, 3000)
}

export async function getWalkingRoute(origin: MapCoordinate, destination: MapCoordinate) {
  return One.MapServices.directions(origin, destination, 'walking')
}
```

### Autocomplete

```ts fileName=lib/autocomplete.ts
import { One } from 'one'

type MapCoordinate = { latitude: number; longitude: number }

export async function pickFirstSuggestion(query: string, center: MapCoordinate) {
  const suggestions = await One.MapServices.autocomplete(query, center)
  if (!suggestions.length) return null
  return One.MapServices.resolveSuggestion(suggestions[0]!.id)
}
```

Each new `autocomplete` call cancels the one still running, which
rejects with `E_MAP_CANCELED`, so you can call it on every keystroke. A
query with no answer after 20 seconds rejects with `E_MAP_TIMEOUT`.
Only ids from the latest `autocomplete` result resolve; each new result
replaces the last.

## API reference

| Method | Signature | Description |
| --- | --- | --- |
| `search` | `(query: string, center: MapCoordinate, radiusMeters?: number) => Promise<MapPlace[]>` | Places matching `query` near `center`. `radiusMeters` is 100 to 50,000 and defaults to `5000`. |
| `autocomplete` | `(query: string, center: MapCoordinate, radiusMeters?: number) => Promise<MapSuggestion[]>` | Completions for a partial query, each with `id`, `title` and `subtitle`. |
| `resolveSuggestion` | `(id: string) => Promise<MapPlace>` | The place behind a suggestion id. |
| `directions` | `(origin: MapCoordinate, destination: MapCoordinate, transport?: 'driving' \| 'walking') => Promise<MapRoute>` | A route with `distanceMeters`, `expectedTravelTimeSeconds`, `polyline` and `steps`. `transport` defaults to `'driving'`. |

A `MapPlace` has `name`, `address` and `coordinate`. Each route step has
`instructions` and `distanceMeters`.

Failures reject with an `Error` whose `code` is `E_MAP_INPUT` (an empty
query, an invalid coordinate, a radius outside 100 to 50,000 meters, or an
unknown suggestion id),
`E_MAP_SEARCH`, `E_MAP_AUTOCOMPLETE`, `E_MAP_DIRECTIONS`,
`E_MAP_CANCELED` or `E_MAP_TIMEOUT`.

## Related

- [Map view](map.md)
- [Location](location.md)
- [Geofencing](geofencing.md)
