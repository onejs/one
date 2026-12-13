import { callAndroidService } from '../androidService'
import { MapServices as unavailable } from './unavailable'
import type { MapCoordinate, MapPlace, MapRoute, MapTransport } from './contracts'

export type {
  MapCoordinate,
  MapPlace,
  MapRoute,
  MapRouteStep,
  MapSuggestion,
  MapTransport,
} from './contracts'

// android has no platform place search, autocomplete or directions: search
// is a geocode bounded to the region, directions call Google's Routes API on
// native.app.android.googleMapsApiKey, and autocomplete stays unavailable
export const MapServices = Object.freeze({
  search: (query: string, center: MapCoordinate, radiusMeters = 5000) =>
    callAndroidService<MapPlace[]>('Location', 'searchPlaces', {
      query,
      center,
      radiusMeters,
    }),
  autocomplete: unavailable.autocomplete,
  resolveSuggestion: unavailable.resolveSuggestion,
  directions: (
    origin: MapCoordinate,
    destination: MapCoordinate,
    transport: MapTransport = 'driving',
  ) =>
    callAndroidService<MapRoute>('Location', 'directions', {
      origin,
      destination,
      transport,
    }),
})
