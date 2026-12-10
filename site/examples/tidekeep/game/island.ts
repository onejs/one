// the island as plain data, so the route map can be computed in a background worker

export const RADIUS = 6
export const STEP = 0.45
export const BASE = 0.3
const SQRT3 = Math.sqrt(3)

export type Tile = {
  index: number
  q: number
  r: number
  x: number
  z: number
  height: number
  rock: boolean
  gate: boolean
  neighbors: number[]
}

export type Island = {
  tiles: Tile[]
  gates: number[]
  center: number
  byKey: Map<number, number>
}

const directions = [
  [1, 0],
  [1, -1],
  [0, -1],
  [-1, 0],
  [-1, 1],
  [0, 1],
]

export const key = (q: number, r: number) => (q + 32) * 64 + (r + 32)
export const toWorld = (q: number, r: number) => ({ x: SQRT3 * (q + r / 2), z: 1.5 * r })
export const top = (height: number) => BASE + height * STEP
export const waterLevel = (tide: number) => BASE - 0.16 + tide * STEP

export function tileAt(island: Island, x: number, z: number) {
  const qf = (SQRT3 / 3) * x - z / 3
  const rf = (2 / 3) * z
  const sf = -qf - rf
  let q = Math.round(qf)
  let r = Math.round(rf)
  const s = Math.round(sf)
  const dq = Math.abs(q - qf)
  const dr = Math.abs(r - rf)
  const ds = Math.abs(s - sf)
  if (dq > dr && dq > ds) q = -r - s
  else if (dr > ds) r = -q - s
  return island.byKey.get(key(q, r))
}

/** a lumpy island: high in the middle, sloping to beaches, with ridges, rocks and three reef gates */
export function makeIsland(random: () => number): Island {
  const bumps = Array.from({ length: 7 }, () => ({
    x: (random() - 0.5) * 14,
    z: (random() - 0.5) * 14,
    h: 0.6 + random() * 1.4,
    s: 2 + random() * 2.5,
  }))
  const tiles: Tile[] = []
  const byKey = new Map<number, number>()
  for (let q = -RADIUS; q <= RADIUS; q++)
    for (let r = -RADIUS; r <= RADIUS; r++) {
      const ring = Math.max(Math.abs(q), Math.abs(r), Math.abs(-q - r))
      if (ring > RADIUS) continue
      const { x, z } = toWorld(q, r)
      let h = 4.6 - ring * 0.78
      for (const b of bumps)
        h += b.h * Math.exp(-((x - b.x) ** 2 + (z - b.z) ** 2) / b.s ** 2) * 0.6
      h += (random() - 0.5) * 0.5
      byKey.set(key(q, r), tiles.length)
      tiles.push({
        index: tiles.length,
        q,
        r,
        x,
        z,
        height: Math.max(0, Math.min(5, Math.round(h))),
        rock: ring > 1 && ring < RADIUS && random() < 0.06,
        gate: false,
        neighbors: [],
      })
    }
  for (const tile of tiles)
    for (const [dq, dr] of directions) {
      const next = byKey.get(key(tile.q + dq, tile.r + dr))
      if (next !== undefined) tile.neighbors.push(next)
    }
  const gates = [0, 2, 4].map(
    (d) => byKey.get(key(directions[d][0] * RADIUS, directions[d][1] * RADIUS))!,
  )
  for (const gate of gates)
    Object.assign(tiles[gate], { gate: true, rock: false, height: 0 })
  const center = byKey.get(key(0, 0))!
  tiles[center].rock = false
  return { tiles, gates, center, byKey }
}

export type RouteInput = {
  tiles: Pick<Tile, 'height' | 'rock' | 'gate' | 'neighbors'>[]
  center: number
  tide: number
  /** tiles walkers cannot cross, such as coral walls */
  blocked: number[]
}

/**
 * the cost to reach the lighthouse from every tile, or -1 where it cannot be
 * reached. Walkers step to whichever neighbour costs least. Flooded shallows are
 * cheaper: sea creatures are quicker there.
 */
export function routeCosts({ tiles, center, tide, blocked }: RouteInput) {
  const closed = new Set(blocked)
  const cost = new Array<number>(tiles.length).fill(-1)
  cost[center] = 0
  const open: [number, number][] = [[0, center]]
  while (open.length) {
    let best = 0
    for (let i = 1; i < open.length; i++) if (open[i][0] < open[best][0]) best = i
    const [d, at] = open[best]
    open[best] = open[open.length - 1]
    open.pop()
    if (d > cost[at]) continue
    for (const next of tiles[at].neighbors) {
      const tile = tiles[next]
      if (tile.rock || closed.has(next)) continue
      const flooded = !tile.gate && tile.height < tide
      const nd = d + (flooded ? 0.7 : 1 + Math.abs(tile.height - tiles[at].height) * 0.35)
      if (cost[next] < 0 || nd < cost[next]) {
        cost[next] = nd
        open.push([nd, next])
      }
    }
  }
  return cost
}
