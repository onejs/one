export type Vec2Tuple = readonly [number, number]
export type Vec3Tuple = readonly [number, number, number]
export type Vec4Tuple = readonly [number, number, number, number]

export function clamp(value: number, min: number, max: number) {
  return value < min ? min : value > max ? max : value
}

export function lerp(a: number, b: number, t: number) {
  return a + (b - a) * t
}

/** frame-rate independent exponential damping toward `target` */
export function damp(current: number, target: number, lambda: number, dt: number) {
  return lerp(current, target, 1 - Math.exp(-lambda * dt))
}

export function smoothstep(edge0: number, edge1: number, x: number) {
  const t = clamp((x - edge0) / (edge1 - edge0), 0, 1)
  return t * t * (3 - 2 * t)
}

/** a linear rgba colour from css hex, the space lighting runs in */
export function color(hex: string, alpha = 1): [number, number, number, number] {
  const value = Number.parseInt(hex.replace('#', ''), 16)
  const channel = (shift: number) => {
    const c = ((value >> shift) & 255) / 255
    return c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4
  }
  return [channel(16), channel(8), channel(0), alpha]
}

/** blackbody colour temperature in kelvin (1000..40000), linear rgb */
export function kelvin(temperature: number): [number, number, number] {
  const t = clamp(temperature, 1000, 40000) / 100
  const r = t <= 66 ? 255 : clamp(329.698727446 * (t - 60) ** -0.1332047592, 0, 255)
  const g =
    t <= 66
      ? clamp(99.4708025861 * Math.log(t) - 161.1195681661, 0, 255)
      : clamp(288.1221695283 * (t - 60) ** -0.0755148492, 0, 255)
  const b =
    t >= 66
      ? 255
      : t <= 19
        ? 0
        : clamp(138.5177312231 * Math.log(t - 10) - 305.0447927307, 0, 255)
  const toLinear = (c: number) => {
    const s = c / 255
    return s <= 0.04045 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4
  }
  return [toLinear(r), toLinear(g), toLinear(b)]
}

/** a rotation quaternion that rolls about z, pitches about x, then yaws about y; yaw 0 faces +z */
export function turn(yaw: number, pitch = 0, roll = 0): [number, number, number, number] {
  const sy = Math.sin(yaw / 2),
    cy = Math.cos(yaw / 2)
  const sx = Math.sin(pitch / 2),
    cx = Math.cos(pitch / 2)
  const sz = Math.sin(roll / 2),
    cz = Math.cos(roll / 2)
  return [
    cy * sx * cz + sy * cx * sz,
    sy * cx * cz - cy * sx * sz,
    cy * cx * sz - sy * sx * cz,
    cy * cx * cz + sy * sx * sz,
  ]
}

export function normalize3(v: Vec3Tuple): [number, number, number] {
  const len = Math.hypot(v[0], v[1], v[2])
  return len > 1e-8 ? [v[0] / len, v[1] / len, v[2] / len] : [0, 0, 1]
}

export function dot3(a: Vec3Tuple, b: Vec3Tuple) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}

export function cross3(a: Vec3Tuple, b: Vec3Tuple): [number, number, number] {
  return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
}

/** rotation quaternion whose local +z forward points along `direction` */
export function aim(
  direction: Vec3Tuple,
  up: Vec3Tuple = [0, 1, 0],
): [number, number, number, number] {
  const f = normalize3(direction)
  const ref = Math.abs(dot3(f, normalize3(up))) > 0.999 ? ([0, 0, 1] as const) : up
  const r = normalize3(cross3(ref, f))
  const u = cross3(f, r)
  return quatFromBasis(r, u, f)
}

/** Transform initializer placing an entity at `eye` looking along +z toward `target` */
export function lookAt(
  eye: Vec3Tuple,
  target: Vec3Tuple,
  up: Vec3Tuple = [0, 1, 0],
): { position: [number, number, number]; rotation: [number, number, number, number] } {
  const dir: [number, number, number] = [
    target[0] - eye[0],
    target[1] - eye[1],
    target[2] - eye[2],
  ]
  return {
    position: [eye[0], eye[1], eye[2]],
    rotation: aim(dir, up),
  }
}

/** rotation quaternion from orthonormal right (x), up (y), forward (z) basis columns */
export function quatFromBasis(
  r: Vec3Tuple,
  u: Vec3Tuple,
  f: Vec3Tuple,
): [number, number, number, number] {
  const m00 = r[0],
    m01 = u[0],
    m02 = f[0]
  const m10 = r[1],
    m11 = u[1],
    m12 = f[1]
  const m20 = r[2],
    m21 = u[2],
    m22 = f[2]
  const trace = m00 + m11 + m22
  let x: number, y: number, z: number, w: number
  if (trace > 0) {
    const s = Math.sqrt(trace + 1) * 2
    w = 0.25 * s
    x = (m21 - m12) / s
    y = (m02 - m20) / s
    z = (m10 - m01) / s
  } else if (m00 > m11 && m00 > m22) {
    const s = Math.sqrt(1 + m00 - m11 - m22) * 2
    w = (m21 - m12) / s
    x = 0.25 * s
    y = (m01 + m10) / s
    z = (m02 + m20) / s
  } else if (m11 > m22) {
    const s = Math.sqrt(1 + m11 - m00 - m22) * 2
    w = (m02 - m20) / s
    x = (m01 + m10) / s
    y = 0.25 * s
    z = (m12 + m21) / s
  } else {
    const s = Math.sqrt(1 + m22 - m00 - m11) * 2
    w = (m10 - m01) / s
    x = (m02 + m20) / s
    y = (m12 + m21) / s
    z = 0.25 * s
  }
  const len = Math.hypot(x, y, z, w) || 1
  return [x / len, y / len, z / len, w / len]
}

export function quatMul(
  ax: number,
  ay: number,
  az: number,
  aw: number,
  bx: number,
  by: number,
  bz: number,
  bw: number,
  out: Float32Array | number[],
  offset = 0,
) {
  out[offset] = aw * bx + ax * bw + ay * bz - az * by
  out[offset + 1] = aw * by - ax * bz + ay * bw + az * bx
  out[offset + 2] = aw * bz + ax * by - ay * bx + az * bw
  out[offset + 3] = aw * bw - ax * bx - ay * by - az * bz
}

export function quatRotateVec(
  qx: number,
  qy: number,
  qz: number,
  qw: number,
  vx: number,
  vy: number,
  vz: number,
  out: Float32Array | number[],
  offset = 0,
) {
  const tx = 2 * (qy * vz - qz * vy)
  const ty = 2 * (qz * vx - qx * vz)
  const tz = 2 * (qx * vy - qy * vx)
  out[offset] = vx + qw * tx + (qy * tz - qz * ty)
  out[offset + 1] = vy + qw * ty + (qz * tx - qx * tz)
  out[offset + 2] = vz + qw * tz + (qx * ty - qy * tx)
}

export function quatConjugate(q: Vec4Tuple): [number, number, number, number] {
  return [-q[0], -q[1], -q[2], q[3]]
}

export function quatSlerp(
  a: Vec4Tuple,
  b: Vec4Tuple,
  t: number,
): [number, number, number, number] {
  let bx = b[0],
    by = b[1],
    bz = b[2],
    bw = b[3]
  let cos = a[0] * bx + a[1] * by + a[2] * bz + a[3] * bw
  if (cos < 0) {
    cos = -cos
    bx = -bx
    by = -by
    bz = -bz
    bw = -bw
  }
  let s0: number, s1: number
  if (1 - cos > 1e-4) {
    const omega = Math.acos(clamp(cos, -1, 1))
    const sin = Math.sin(omega)
    s0 = Math.sin((1 - t) * omega) / sin
    s1 = Math.sin(t * omega) / sin
  } else {
    s0 = 1 - t
    s1 = t
  }
  const x = s0 * a[0] + s1 * bx
  const y = s0 * a[1] + s1 * by
  const z = s0 * a[2] + s1 * bz
  const w = s0 * a[3] + s1 * bw
  const len = Math.hypot(x, y, z, w) || 1
  return [x / len, y / len, z / len, w / len]
}

export function mat4Identity(): Float32Array {
  const m = new Float32Array(16)
  m[0] = m[5] = m[10] = m[15] = 1
  return m
}

export function mat4Multiply(
  a: ArrayLike<number>,
  b: ArrayLike<number>,
  out = new Float32Array(16),
): Float32Array {
  for (let col = 0; col < 16; col += 4) {
    const b0 = b[col],
      b1 = b[col + 1],
      b2 = b[col + 2],
      b3 = b[col + 3]
    out[col] = a[0] * b0 + a[4] * b1 + a[8] * b2 + a[12] * b3
    out[col + 1] = a[1] * b0 + a[5] * b1 + a[9] * b2 + a[13] * b3
    out[col + 2] = a[2] * b0 + a[6] * b1 + a[10] * b2 + a[14] * b3
    out[col + 3] = a[3] * b0 + a[7] * b1 + a[11] * b2 + a[15] * b3
  }
  return out
}

/** view matrix for a camera at `position` with rotation `q` where local +z is forward */
export function mat4ViewFromPose(
  position: Vec3Tuple,
  q: Vec4Tuple,
  out = new Float32Array(16),
): {
  view: Float32Array
  right: [number, number, number]
  up: [number, number, number]
  forward: [number, number, number]
} {
  const tmp = [0, 0, 0]
  quatRotateVec(q[0], q[1], q[2], q[3], 1, 0, 0, tmp)
  const right: [number, number, number] = [tmp[0], tmp[1], tmp[2]]
  quatRotateVec(q[0], q[1], q[2], q[3], 0, 1, 0, tmp)
  const up: [number, number, number] = [tmp[0], tmp[1], tmp[2]]
  quatRotateVec(q[0], q[1], q[2], q[3], 0, 0, 1, tmp)
  const forward: [number, number, number] = [tmp[0], tmp[1], tmp[2]]
  // WebGPU / right-handed view space: camera looks down -z_view, so z_view = -forward
  const zx = -forward[0],
    zy = -forward[1],
    zz = -forward[2]
  // right_view = cross(up, z_view) = -right so +x_screen goes right when looking along +z forward
  const rx = -right[0],
    ry = -right[1],
    rz = -right[2]
  out[0] = rx
  out[1] = up[0]
  out[2] = zx
  out[3] = 0
  out[4] = ry
  out[5] = up[1]
  out[6] = zy
  out[7] = 0
  out[8] = rz
  out[9] = up[2]
  out[10] = zz
  out[11] = 0
  out[12] = -(rx * position[0] + ry * position[1] + rz * position[2])
  out[13] = -(up[0] * position[0] + up[1] * position[1] + up[2] * position[2])
  out[14] = -(zx * position[0] + zy * position[1] + zz * position[2])
  out[15] = 1
  return { view: out, right: [rx, ry, rz], up, forward }
}

/** WebGPU [0, 1] depth perspective projection with optional viewOffset and oblique clipPlane (view space) */
export function mat4Perspective(
  fov: number,
  aspect: number,
  near: number,
  far: number,
  viewOffset: Vec2Tuple = [0, 0],
  clipPlane?: Vec4Tuple,
  out = new Float32Array(16),
): Float32Array {
  out.fill(0)
  const f = 1 / Math.tan(fov * 0.5)
  out[0] = f / Math.max(aspect, 1e-5)
  out[5] = f
  out[8] = -viewOffset[0] * 2
  out[9] = viewOffset[1] * 2
  out[10] = far / (near - far)
  out[11] = -1
  out[14] = (near * far) / (near - far)
  if (
    clipPlane &&
    (clipPlane[0] !== 0 || clipPlane[1] !== 0 || clipPlane[2] !== 0 || clipPlane[3] !== 0)
  ) {
    applyObliqueClipPlane(out, clipPlane)
  }
  return out
}

/** WebGPU [0, 1] depth orthographic projection */
export function mat4Ortho(
  height: number,
  aspect: number,
  near: number,
  far: number,
  out = new Float32Array(16),
): Float32Array {
  out.fill(0)
  const halfH = Math.max(height * 0.5, 1e-5)
  const halfW = halfH * Math.max(aspect, 1e-5)
  out[0] = 1 / halfW
  out[5] = 1 / halfH
  out[10] = 1 / (near - far)
  out[14] = near / (near - far)
  out[15] = 1
  return out
}

/** Lengyel oblique near-plane clipping in WebGPU [0, 1] NDC */
function applyObliqueClipPlane(proj: Float32Array, plane: Vec4Tuple) {
  const qx = (Math.sign(plane[0]) + proj[8]) / proj[0]
  const qy = (Math.sign(plane[1]) + proj[9]) / proj[5]
  const qz = -1
  const qw = (1 + proj[10]) / proj[14]
  const dot = plane[0] * qx + plane[1] * qy + plane[2] * qz + plane[3] * qw
  if (Math.abs(dot) < 1e-6) return
  const scale = -1 / dot
  proj[2] = plane[0] * scale
  proj[6] = plane[1] * scale
  proj[10] = plane[2] * scale
  proj[14] = plane[3] * scale
}

export const Vec3 = Object.freeze({
  normalize: normalize3,
  dot: dot3,
  cross: cross3,
  add: (a: Vec3Tuple, b: Vec3Tuple): [number, number, number] => [
    a[0] + b[0],
    a[1] + b[1],
    a[2] + b[2],
  ],
  sub: (a: Vec3Tuple, b: Vec3Tuple): [number, number, number] => [
    a[0] - b[0],
    a[1] - b[1],
    a[2] - b[2],
  ],
  scale: (v: Vec3Tuple, s: number): [number, number, number] => [
    v[0] * s,
    v[1] * s,
    v[2] * s,
  ],
  length: (v: Vec3Tuple) => Math.hypot(v[0], v[1], v[2]),
  distance: (a: Vec3Tuple, b: Vec3Tuple) =>
    Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]),
  lerp: (a: Vec3Tuple, b: Vec3Tuple, t: number): [number, number, number] => [
    lerp(a[0], b[0], t),
    lerp(a[1], b[1], t),
    lerp(a[2], b[2], t),
  ],
})

export const Quat = Object.freeze({
  identity: [0, 0, 0, 1] as const,
  turn,
  aim,
  fromBasis: quatFromBasis,
  conjugate: quatConjugate,
  slerp: quatSlerp,
  multiply: (a: Vec4Tuple, b: Vec4Tuple): [number, number, number, number] => {
    const out: [number, number, number, number] = [0, 0, 0, 1]
    quatMul(a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3], out)
    return out
  },
  rotate: (q: Vec4Tuple, v: Vec3Tuple): [number, number, number] => {
    const out: [number, number, number] = [0, 0, 0]
    quatRotateVec(q[0], q[1], q[2], q[3], v[0], v[1], v[2], out)
    return out
  },
})

export const Mat4 = Object.freeze({
  identity: mat4Identity,
  multiply: mat4Multiply,
  viewFromPose: mat4ViewFromPose,
  perspective: mat4Perspective,
  ortho: mat4Ortho,
})
