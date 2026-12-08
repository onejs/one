import type {
  MapCoordinate,
  MapPlace,
  MapSuggestion,
  MapRouteStep,
  MapRoute,
  MapTransport,
} from '../map-services/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneMapServices extends HybridObject<{
  ios: 'swift'
  android: 'kotlin'
}> {
  search(query: string, center: MapCoordinate, radiusMeters: number): Promise<MapPlace[]>
  autocomplete(
    query: string,
    center: MapCoordinate,
    radiusMeters: number,
  ): Promise<MapSuggestion[]>
  resolveSuggestion(id: string): Promise<MapPlace>
  directions(
    origin: MapCoordinate,
    destination: MapCoordinate,
    transport: MapTransport,
  ): Promise<MapRoute>
}
