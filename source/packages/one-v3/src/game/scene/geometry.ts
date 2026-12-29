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
type Builder = ReturnType<typeof builder>

function builder(points: number, faces: number) {
  return {
    vertices: new Float32Array(9 * points),
    indices: new Uint32Array(3 * faces),
    nextVertex: 0,
    nextIndex: 0,
  }
}

function face(b: Builder, x: number, y: number, z: number) {
  const i = b.nextIndex
  b.indices[i] = x
  b.indices[i + 1] = y
  b.indices[i + 2] = z
  b.nextIndex += 3
}

function rgb(paint: Paint): Rgb {
  if (typeof paint !== 'string') return paint
  const [r, g, b] = color(paint)
  return [r, g, b]
}

function radiusOf(v: Float32Array) {
  let squared = 0
  for (let i = 0; i < v.length; i += 9)
    squared = Math.max(squared, v[i] ** 2 + v[i + 1] ** 2 + v[i + 2] ** 2)
  return Math.sqrt(squared)
}

function finish({ vertices, indices }: Builder): Geometry {
  return { vertices, indices, radius: radiusOf(vertices) }
}

function vertex(b: Builder, p: Rgb, n: Rgb, c: Rgb) {
  return writeVertex(b, p[0], p[1], p[2], n[0], n[1], n[2], c)
}

function writeVertex(
  b: Builder,
  x: number,
  y: number,
  z: number,
  nx: number,
  ny: number,
  nz: number,
  c: Rgb,
) {
  const v = b.vertices,
    i = b.nextVertex++,
    at = i * 9
  v[at] = x
  v[at + 1] = y
  v[at + 2] = z
  v[at + 3] = nx
  v[at + 4] = ny
  v[at + 5] = nz
  v[at + 6] = c[0]
  v[at + 7] = c[1]
  v[at + 8] = c[2]
  return i
}

/** a flat-shaded quad from four corners in counter-clockwise order seen from outside */
function quad(b: Builder, a: Rgb, b1: Rgb, c: Rgb, d: Rgb, paint: Rgb) {
  const n = cross(
    [c[0] - a[0], c[1] - a[1], c[2] - a[2]],
    [d[0] - b1[0], d[1] - b1[1], d[2] - b1[2]],
  )
  const i = vertex(b, a, n, paint)
  vertex(b, b1, n, paint)
  vertex(b, c, n, paint)
  vertex(b, d, n, paint)
  face(b, i, i + 1, i + 2)
  face(b, i, i + 2, i + 3)
}

function triangle(b: Builder, a: Rgb, b1: Rgb, c: Rgb, paint: Rgb) {
  const n = normal(a, b1, c)
  const i = vertex(b, a, n, paint)
  vertex(b, b1, n, paint)
  vertex(b, c, n, paint)
  face(b, i, i + 1, i + 2)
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
  const side = rgb(paint)
  const capPaint = rgb(cap)
  sides = Math.ceil(sides)
  if (sides <= 0) return finish(builder(0, 0))
  const caps = Number(radius > 0) + Number(top > 0)
  // flat sides need four corners, or three when one end is a point.
  const corners = smooth ? 2 : caps === 2 ? 4 : caps * 3
  const b = builder(sides * corners + (sides + 1) * caps, 2 * sides * caps)
  const base: Rgb[] = [],
    lid: Rgb[] = []
  const length = Math.hypot(height, radius - top) || 1
  const radial = Math.abs(height) / length
  const rise = ((height < 0 ? -1 : 1) * (radius - top)) / length
  for (let i = 0; i < sides; i++) {
    const a = angle + (i / sides) * Math.PI * 2
    const x = Math.cos(a),
      z = Math.sin(a)
    base.push([x * radius, 0, z * radius])
    lid.push([x * top, height, z * top])
    if (smooth) {
      const n: Rgb = [x * radial, rise, z * radial]
      vertex(b, base[i], n, side)
      vertex(b, lid[i], n, side)
    }
  }
  // keep the flat caps separate from the sides, with one centre and one rim each.
  const fan = (ring: Rgb[], y: number, normal: Rgb) => {
    const center = vertex(b, [0, y, 0], normal, capPaint)
    for (const p of ring) vertex(b, p, normal, capPaint)
    return center
  }
  const low = radius > 0 ? fan(base, 0, [0, -1, 0]) : -1
  const high = top > 0 ? fan(lid, height, [0, 1, 0]) : -1
  for (let i = 0; i < sides; i++) {
    const j = (i + 1) % sides
    if (smooth) {
      if (high >= 0) face(b, i * 2, i * 2 + 1, j * 2 + 1)
      if (low >= 0) face(b, i * 2, j * 2 + 1, j * 2)
    } else if (high >= 0 && low >= 0) quad(b, base[i], lid[i], lid[j], base[j], side)
    else if (high >= 0) triangle(b, base[i], lid[i], lid[j], side)
    else if (low >= 0) triangle(b, base[i], lid[j], base[j], side)
    if (high >= 0) face(b, high, high + 1 + j, high + 1 + i)
    if (low >= 0) face(b, low, low + 1 + i, low + 1 + j)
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
  const b = builder(24, 12)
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

function circle(n: number) {
  const values = new Float64Array(2 * (n + 1))
  for (let i = 0; i <= n; i++) {
    const a = (i / n) * Math.PI * 2
    values[i * 2] = Math.cos(a)
    values[i * 2 + 1] = Math.sin(a)
  }
  return values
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
  if (segments <= 0 || rings < 2) return finish(builder(0, 0))
  const faces = 2 * segments * (rings - 1)
  const b = builder(flat ? faces * 3 : segments * (rings - 1) + 2, faces)
  const c = rgb(paint)
  const ring = circle(segments)
  const at = (i: number, j: number): Rgb => {
    const theta = (j / rings) * Math.PI
    const r = Math.sin(theta)
    return [
      r * ring[i * 2] * radius,
      Math.cos(theta) * radius,
      r * ring[i * 2 + 1] * radius,
    ]
  }
  if (!flat) {
    // each pole is one vertex. wrap the last face of every band to the first.
    for (let j = 0; j <= rings; j++) {
      const count = j === 0 || j === rings ? 1 : segments
      const theta = (j / rings) * Math.PI
      const y = Math.cos(theta),
        r = Math.sin(theta)
      for (let i = 0; i < count; i++) {
        const x = r * ring[i * 2],
          z = r * ring[i * 2 + 1]
        writeVertex(b, x * radius, y * radius, z * radius, x, y, z, c)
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
      if (j > 0) face(b, row - segments + i, right, below)
      if (j < rings - 1) face(b, right, row + next, below)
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
  if (segments <= 0 || sides <= 0) return finish(builder(0, 0))
  const count = segments * sides
  const b = builder(count, count * 2)
  const ring = circle(sides)
  const c = rgb(paint)
  for (let i = 0; i < segments; i++) {
    const u = (i / segments) * Math.PI * 2
    const x = Math.cos(u),
      z = Math.sin(u)
    const row = i * sides
    const next = ((i + 1) % segments) * sides
    for (let j = 0; j < sides; j++) {
      const radial = ring[j * 2],
        y = ring[j * 2 + 1]
      const r = radius + tube * radial
      writeVertex(b, r * x, tube * y, r * z, radial * x, y, radial * z, c)
      const k = (j + 1) % sides
      face(b, row + j, row + k, next + k)
      face(b, row + j, next + k, next + j)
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
  segments = Math.max(1, Math.ceil(segments))
  const b = builder((segments + 1) ** 2, 2 * segments ** 2)
  const c = rgb(paint)
  for (let j = 0; j <= segments; j++)
    for (let i = 0; i <= segments; i++)
      writeVertex(
        b,
        (i / segments - 0.5) * size,
        0,
        (j / segments - 0.5) * size,
        0,
        1,
        0,
        c,
      )
  const row = segments + 1
  for (let j = 0; j < segments; j++)
    for (let i = 0; i < segments; i++) {
      const a = j * row + i
      face(b, a, a + row, a + row + 1)
      face(b, a, a + row + 1, a + 1)
    }
  return finish(b)
}

export type Place = {
  position?: Rgb
  /** euler angles in radians, applied y then x then z */
  rotation?: Rgb
  scale?: Rgb | number
}

const origin: Rgb = [0, 0, 0]

/** a copy of the geometry moved, turned and scaled */
export function place(
  geometry: Geometry,
  { position = origin, rotation = origin, scale = 1 }: Place,
): Geometry {
  const [rx, ry, rz] = rotation
  const [sx, sy, sz] = typeof scale === 'number' ? [scale, scale, scale] : scale
  const cosX = Math.cos(rx),
    sinX = Math.sin(rx)
  const cosY = Math.cos(ry),
    sinY = Math.sin(ry)
  const cosZ = Math.cos(rz),
    sinZ = Math.sin(rz)
  const moved = copy(geometry)
  const v = moved.vertices
  function turn(i: number, x: number, y: number, z: number, offset: Rgb) {
    const x1 = cosY * x + sinY * z
    const z1 = -sinY * x + cosY * z
    const y2 = cosX * y - sinX * z1
    v[i] = cosZ * x1 - sinZ * y2 + offset[0]
    v[i + 1] = sinZ * x1 + cosZ * y2 + offset[1]
    v[i + 2] = sinX * y + cosX * z1 + offset[2]
  }
  for (let i = 0; i < v.length; i += 9) {
    turn(i, v[i] * sx, v[i + 1] * sy, v[i + 2] * sz, position)
    const x = v[i + 3] / sx,
      y = v[i + 4] / sy,
      z = v[i + 5] / sz
    const inverse = 1 / (Math.sqrt(x * x + y * y + z * z) || 1)
    turn(i + 3, x * inverse, y * inverse, z * inverse, origin)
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
    const faces = part.indices
    for (let i = 0; i < faces.length; i++) indices[index++] = faces[i] + base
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
