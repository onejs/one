import { rethrowNativeError } from '../nativeError'
import { createNativeService, isAndroid } from '../serviceDriver.native'
import { MapServices as unavailableMapServices } from './unavailable'
import type { OneMapServices } from '../specs/OneMapServices.nitro'
import type {
  MapCoordinate,
  MapPlace,
  MapRoute,
  MapSuggestion,
  MapTransport,
} from './contracts'

export type {
  MapCoordinate,
  MapPlace,
  MapRoute,
  MapRouteStep,
  MapSuggestion,
  MapTransport,
} from './contracts'

let hybrid: OneMapServices | undefined

function native(): OneMapServices {
  hybrid ??= createNativeService<OneMapServices>('OneMapServices')
  return hybrid
}

function search(
  query: string,
  center: MapCoordinate,
  radiusMeters = 5000,
): Promise<MapPlace[]> {
  return native().search(query, center, radiusMeters).catch(rethrowNativeError)
}

function autocomplete(
  query: string,
  center: MapCoordinate,
  radiusMeters = 5000,
): Promise<MapSuggestion[]> {
  return native().autocomplete(query, center, radiusMeters).catch(rethrowNativeError)
}

function resolveSuggestion(id: string): Promise<MapPlace> {
  return native().resolveSuggestion(id).catch(rethrowNativeError)
}

function directions(
  origin: MapCoordinate,
  destination: MapCoordinate,
  transport: MapTransport = 'driving',
): Promise<MapRoute> {
  return native().directions(origin, destination, transport).catch(rethrowNativeError)
}

const nativeMapServices = Object.freeze({
  search,
  autocomplete,
  resolveSuggestion,
  directions,
})

// android has no platform autocomplete or directions service, so only
// search runs natively; the rest keep their per-method unavailable
// contract instead of kotlin stubs.
const androidMapServices = Object.freeze({
  search: nativeMapServices.search,
  autocomplete: unavailableMapServices.autocomplete,
  resolveSuggestion: unavailableMapServices.resolveSuggestion,
  directions: unavailableMapServices.directions,
})

export const MapServices: typeof nativeMapServices = isAndroid()
  ? androidMapServices
  : nativeMapServices
