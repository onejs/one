import { routeCosts, type RouteInput } from './island'

/** recomputes the route map off the app thread, so building a wall never costs a frame */
export async function routeInBackground(input: RouteInput) {
  'use background'
  return routeCosts(input)
}
