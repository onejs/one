import { info } from '../assets'
import { color } from '../math'
import { meshStore, type Geometry, type MeshGeometry } from './components'

/** copy the resident mesh in local space, without starting a load or following a fallback */
export function read(mesh: number): Geometry | undefined {
  if (info(mesh).state !== 'ready') return
  const source = meshStore.get(mesh)
  return source && copy(source)
}

function copy(source: MeshGeometry): MeshGeometry {
  const { vertices, indices, radius, uv, uv1, custom, alpha, skin } = source
  return {
    vertices: vertices.slice(),
    indices: indices.slice(),
    radius,
    uv: uv?.slice(),
    uv1: uv1?.slice(),
    custom: custom?.slice(),
    alpha: alpha?.slice(),
    skin: skin && { joints: skin.joints.slice(), weights: skin.weights.slice() },
  }
}

type Rgb = readonly [number, number, number]
type Paint = string | Rgb
type Builder = { vertices: number[]; indices: number[] }

function rgb(paint: Paint): Rgb {
  if (typeof paint !== 'string') return paint
  const [r, g, b] = color(paint)
  return [r, g, b]
}

function radiusOf(vertices: number[] | Float32Array) {
  let radius = 0
  for (let i = 0; i < vertices.length; i += 9)
    radius = Math.max(radius, Math.hypot(vertices[i], vertices[i + 1], vertices[i + 2]))
  return radius
}

function finish({ vertices, indices }: Builder): Geometry {
  return {
    vertices: new Float32Array(vertices),
    indices: new Uint32Array(indices),
    radius: radiusOf(vertices),
  }
}

function vertex(b: Builder, p: Rgb, n: Rgb, c: Rgb) {
  b.vertices.push(p[0], p[1], p[2], n[0], n[1], n[2], c[0], c[1], c[2])
  return b.vertices.length / 9 - 1
}

/** a flat-shaded quad from four corners in counter-clockwise order seen from outside */
function quad(b: Builder, a: Rgb, b1: Rgb, c: Rgb, d: Rgb, paint: Rgb) {
  // from the diagonals, so a quad with one collapsed edge (a cone's side) still gets its normal
  const n = cross(
    [c[0] - a[0], c[1] - a[1], c[2] - a[2]],
    [d[0] - b1[0], d[1] - b1[1], d[2] - b1[2]],
  )
  const i = vertex(b, a, n, paint)
  vertex(b, b1, n, paint)
  vertex(b, c, n, paint)
  vertex(b, d, n, paint)
  b.indices.push(i, i + 1, i + 2, i, i + 2, i + 3)
}

function triangle(b: Builder, a: Rgb, b1: Rgb, c: Rgb, paint: Rgb) {
  const n = normal(a, b1, c)
  const i = vertex(b, a, n, paint)
  vertex(b, b1, n, paint)
  vertex(b, c, n, paint)
  b.indices.push(i, i + 1, i + 2)
}

function normal(a: Rgb, b: Rgb, c: Rgb): Rgb {
  return cross(
    [b[0] - a[0], b[1] - a[1], b[2] - a[2]],
    [c[0] - a[0], c[1] - a[1], c[2] - a[2]],
  )
}

/** the unit cross product */
function cross(u: Rgb, v: Rgb): Rgb {
  const x = u[1] * v[2] - u[2] * v[1],
    y = u[2] * v[0] - u[0] * v[2],
    z = u[0] * v[1] - u[1] * v[0]
  const l = Math.hypot(x, y, z) || 1
  return [x / l, y / l, z / l]
}

/** a prism or frustum with `sides` faces; six sides makes a hex column. y runs from 0 to height */
export function prism({
  sides = 6,
  radius = 1,
  top = radius,
  height = 1,
  paint = '#ffffff',
  cap = paint,
  angle = Math.PI / 6,
  smooth = false,
}: {
  sides?: number
  radius?: number
  top?: number
  height?: number
  paint?: Paint
  cap?: Paint
  angle?: number
  smooth?: boolean
}) {
  const b: Builder = { vertices: [], indices: [] }
  const side = rgb(paint)
  const capPaint = rgb(cap)
  const ring = (r: number, y: number, i: number): Rgb => {
    const a = angle + (i / sides) * Math.PI * 2
    return [Math.cos(a) * r, y, Math.sin(a) * r]
  }
  for (let i = 0; i < sides; i++) {
    const a0 = ring(radius, 0, i),
      a1 = ring(radius, 0, i + 1)
    const b0 = ring(top, height, i),
      b1 = ring(top, height, i + 1)
    if (smooth) {
      const outward = (t: number): Rgb => {
        const a = angle + t * Math.PI * 2
        const slope = (radius - top) / height
        const l = Math.hypot(1, slope)
        return [Math.cos(a) / l, slope / l, Math.sin(a) / l]
      }
      const s = b.vertices.length / 9
      vertex(b, a0, outward(i / sides), side)
      vertex(b, a1, outward((i + 1) / sides), side)
      vertex(b, b1, outward((i + 1) / sides), side)
      vertex(b, b0, outward(i / sides), side)
      b.indices.push(s, s + 3, s + 2, s, s + 2, s + 1)
    } else quad(b, a0, b0, b1, a1, side)
    if (top > 0) triangle(b, [0, height, 0], b1, b0, capPaint)
    triangle(b, [0, 0, 0], a0, a1, capPaint)
  }
  return finish(b)
}

export function box({
  size = [1, 1, 1],
  paint = '#ffffff',
}: {
  size?: Rgb
  paint?: Paint
}) {
  const b: Builder = { vertices: [], indices: [] }
  const [x, y, z] = [size[0] / 2, size[1] / 2, size[2] / 2]
  const c = rgb(paint)
  const p = (sx: number, sy: number, sz: number): Rgb => [sx * x, sy * y, sz * z]
  quad(b, p(-1, -1, 1), p(1, -1, 1), p(1, 1, 1), p(-1, 1, 1), c)
  quad(b, p(1, -1, -1), p(-1, -1, -1), p(-1, 1, -1), p(1, 1, -1), c)
  quad(b, p(1, -1, 1), p(1, -1, -1), p(1, 1, -1), p(1, 1, 1), c)
  quad(b, p(-1, -1, -1), p(-1, -1, 1), p(-1, 1, 1), p(-1, 1, -1), c)
  quad(b, p(-1, 1, 1), p(1, 1, 1), p(1, 1, -1), p(-1, 1, -1), c)
  quad(b, p(-1, -1, -1), p(1, -1, -1), p(1, -1, 1), p(-1, -1, 1), c)
  return finish(b)
}

/** a uv sphere with smooth normals; `flat` facets it for a low-poly look */
export function sphere({
  radius = 1,
  segments = 12,
  rings = 8,
  paint = '#ffffff',
  flat = false,
}: {
  radius?: number
  segments?: number
  rings?: number
  paint?: Paint
  flat?: boolean
}) {
  segments = Math.ceil(segments)
  rings = Math.ceil(rings)
  const b: Builder = { vertices: [], indices: [] }
  const c = rgb(paint)
  const at = (i: number, j: number, scale = radius): Rgb => {
    const theta = (j / rings) * Math.PI
    const phi = (i / segments) * Math.PI * 2
    return [
      Math.sin(theta) * Math.cos(phi) * scale,
      Math.cos(theta) * scale,
      Math.sin(theta) * Math.sin(phi) * scale,
    ]
  }
  if (!flat && segments > 0 && rings > 1) {
    // each pole is one vertex. wrap the last face of every band to the first.
    for (let j = 0; j <= rings; j++) {
      const count = j === 0 || j === rings ? 1 : segments
      for (let i = 0; i < count; i++) {
        const n = at(i, j, 1)
        vertex(b, [n[0] * radius, n[1] * radius, n[2] * radius], n, c)
      }
    }
  }
  for (let j = 0; j < rings; j++)
    for (let i = 0; i < segments; i++) {
      if (flat) {
        const right = at(i + 1, j)
        const below = at(i, j + 1)
        if (j > 0) triangle(b, at(i, j), right, below, c)
        if (j < rings - 1) triangle(b, right, at(i + 1, j + 1), below, c)
        continue
      }
      const row = 1 + j * segments
      const next = (i + 1) % segments
      const right = j === 0 ? 0 : row - segments + next
      const below = j === rings - 1 ? row : row + i
      if (j > 0) b.indices.push(row - segments + i, right, below)
      if (j < rings - 1) b.indices.push(right, row + next, below)
    }
  return finish(b)
}

export function torus({
  radius = 1,
  tube = 0.1,
  segments = 24,
  sides = 6,
  paint = '#ffffff',
}: {
  radius?: number
  tube?: number
  segments?: number
  sides?: number
  paint?: Paint
}) {
  segments = Math.ceil(segments)
  sides = Math.ceil(sides)
  const b: Builder = { vertices: [], indices: [] }
  const c = rgb(paint)
  for (let i = 0; i < segments; i++) {
    const u = (i / segments) * Math.PI * 2
    const row = i * sides
    const next = ((i + 1) % segments) * sides
    for (let j = 0; j < sides; j++) {
      const v = (j / sides) * Math.PI * 2
      const r = radius + tube * Math.cos(v)
      vertex(
        b,
        [r * Math.cos(u), tube * Math.sin(v), r * Math.sin(u)],
        [Math.cos(v) * Math.cos(u), Math.sin(v), Math.cos(v) * Math.sin(u)],
        c,
      )
      const k = (j + 1) % sides
      b.indices.push(row + j, row + k, next + k, row + j, next + k, next + j)
    }
  }
  return finish(b)
}

/** a flat grid in x and z, `segments` squares on a side, for water and ground */
export function plane({
  size = 1,
  segments = 1,
  paint = '#ffffff',
}: {
  size?: number
  segments?: number
  paint?: Paint
}) {
  const b: Builder = { vertices: [], indices: [] }
  const c = rgb(paint)
  for (let j = 0; j <= segments; j++)
    for (let i = 0; i <= segments; i++)
      vertex(
        b,
        [(i / segments - 0.5) * size, 0, (j / segments - 0.5) * size],
        [0, 1, 0],
        c,
      )
  const row = segments + 1
  for (let j = 0; j < segments; j++)
    for (let i = 0; i < segments; i++) {
      const a = j * row + i
      b.indices.push(a, a + row, a + row + 1, a, a + row + 1, a + 1)
    }
  return finish(b)
}

export type Place = {
  position?: Rgb
  /** euler angles in radians, applied y then x then z */
  rotation?: Rgb
  scale?: Rgb | number
}

/** a copy of the geometry moved, turned and scaled */
export function place(
  geometry: Geometry,
  { position = [0, 0, 0], rotation = [0, 0, 0], scale = 1 }: Place,
): Geometry {
  const [px, py, pz] = position
  const [rx, ry, rz] = rotation
  const [sx, sy, sz] = typeof scale === 'number' ? [scale, scale, scale] : scale
  const turn = (x: number, y: number, z: number): Rgb => {
    const x1 = Math.cos(ry) * x + Math.sin(ry) * z
    const z1 = -Math.sin(ry) * x + Math.cos(ry) * z
    const y2 = Math.cos(rx) * y - Math.sin(rx) * z1
    const z2 = Math.sin(rx) * y + Math.cos(rx) * z1
    return [
      Math.cos(rz) * x1 - Math.sin(rz) * y2,
      Math.sin(rz) * x1 + Math.cos(rz) * y2,
      z2,
    ]
  }
  const moved = copy(geometry)
  const v = moved.vertices
  for (let i = 0; i < v.length; i += 9) {
    const [x, y, z] = turn(v[i] * sx, v[i + 1] * sy, v[i + 2] * sz)
    const [nx, ny, nz] = turn(v[i + 3] / sx, v[i + 4] / sy, v[i + 5] / sz)
    const l = Math.hypot(nx, ny, nz) || 1
    v[i] = x + px
    v[i + 1] = y + py
    v[i + 2] = z + pz
    v[i + 3] = nx / l
    v[i + 4] = ny / l
    v[i + 5] = nz / l
  }
  moved.radius = radiusOf(v)
  return moved
}

/** combine parts into one mesh, so a whole tower is one draw */
export function merge(...parts: Geometry[]): Geometry {
  const vertices = new Float32Array(parts.reduce((sum, p) => sum + p.vertices.length, 0))
  const indices = new Uint32Array(parts.reduce((sum, p) => sum + p.indices.length, 0))
  const merged: MeshGeometry = { vertices, indices, radius: 0 }
  const count = vertices.length / 9
  let base = 0
  let index = 0
  for (const part of parts) {
    vertices.set(part.vertices, base * 9)
    for (const value of part.indices) indices[index++] = value + base
    const { uv, uv1, alpha, custom, skin }: MeshGeometry = part
    if (uv) (merged.uv ??= new Float32Array(count * 2)).set(uv, base * 2)
    if (uv1) (merged.uv1 ??= new Float32Array(count * 2)).set(uv1, base * 2)
    if (custom) (merged.custom ??= new Float32Array(count * 4)).set(custom, base * 4)
    if (alpha) (merged.alpha ??= new Float32Array(count).fill(1)).set(alpha, base)
    // zero weights leave a vertex in its original position
    if (skin) {
      merged.skin ??= {
        joints: new Uint16Array(count * 4),
        weights: new Float32Array(count * 4),
      }
      merged.skin.joints.set(skin.joints, base * 4)
      merged.skin.weights.set(skin.weights, base * 4)
    }
    base += part.vertices.length / 9
  }
  merged.radius = radiusOf(vertices)
  return merged
}
