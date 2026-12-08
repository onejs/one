import { AssetStore } from '../assets'
import type { Vec3Tuple, Vec4Tuple } from '../math'

type Samples = readonly number[] | Float32Array

export type AnimationTrack = {
  readonly node: number
  readonly path: 'translation' | 'rotation' | 'scale'
  readonly times: Samples
  readonly values: Samples
  readonly interpolation?: 'linear' | 'step' | 'cubicSpline'
}

export type SkeletonNode = {
  readonly parent?: number
  readonly translation?: Vec3Tuple
  readonly rotation?: Vec4Tuple
  readonly scale?: Vec3Tuple
}

export type SkeletonData = {
  readonly nodes: readonly SkeletonNode[]
  readonly joints?: readonly number[]
  readonly inverseBindMatrices?: Samples
}

export const clips = /* @__PURE__ */ new AssetStore<Uint32Array>(
  'clip',
  (words) => words.byteLength,
)
export const skeletons = /* @__PURE__ */ new AssetStore<Uint32Array>(
  'skeleton',
  (words) => words.byteLength,
)

const identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
const paths = { translation: 0, rotation: 1, scale: 2 }
const modes = { linear: 0, step: 1, cubicSpline: 2 }

function finite(values: Float32Array, offset: number, count: number) {
  for (let i = offset; i < offset + count; i++)
    if (!Number.isFinite(values[i]))
      throw new RangeError('animation values must be finite')
}

export function encodeClip(tracks: readonly AnimationTrack[]) {
  const size = tracks.reduce(
    (sum, track) => sum + 4 + track.times.length + track.values.length,
    2,
  )
  const words = new Uint32Array(size)
  const floats = new Float32Array(words.buffer)
  words.set([1, tracks.length])
  let offset = 2
  for (const track of tracks) {
    const { node, times, values } = track
    const path = paths[track.path],
      mode = modes[track.interpolation ?? 'linear']
    const count = times.length
    if (
      !Number.isInteger(node) ||
      node < 0 ||
      node >= 0xffffffff ||
      path === undefined ||
      mode === undefined ||
      count < (mode === 2 ? 2 : 1) ||
      values.length !== count * (path === 1 ? 4 : 3) * (mode === 2 ? 3 : 1)
    )
      throw new RangeError('invalid animation track')
    words.set([node, path, mode, count], offset)
    offset += 4
    floats.set(times, offset)
    floats.set(values, offset + count)
    finite(floats, offset, count + values.length)
    for (let i = 0; i < count; i++)
      if (floats[offset + i] < 0 || (i && floats[offset + i] <= floats[offset + i - 1]))
        throw new RangeError('animation keyframe times must increase')
    offset += count + values.length
  }
  return words
}

export function encodeSkeleton({ nodes, joints, inverseBindMatrices }: SkeletonData) {
  const count = nodes.length
  const palette = joints ?? nodes.map((_, i) => i)
  if (
    !count ||
    !palette.length ||
    palette.length > 65536 ||
    (inverseBindMatrices && inverseBindMatrices.length !== palette.length * 16)
  )
    throw new RangeError('invalid animation skeleton')

  const words = new Uint32Array(3 + count * 12 + palette.length * 17)
  const floats = new Float32Array(words.buffer)
  words.set([2, count, palette.length])
  let offset = 3
  const order = new Uint8Array(count)
  const ancestors: number[] = []
  for (let start = 0; start < count; start++) {
    let node = start
    while (node !== -1 && order[node] !== 2) {
      if (!Number.isInteger(node) || node < 0 || node >= count || order[node] === 1)
        throw new RangeError('invalid animation skeleton hierarchy')
      ancestors.push(node)
      order[node] = 1
      node = nodes[node].parent ?? -1
    }
    while (ancestors.length) {
      const index = ancestors.pop()!
      const { parent, translation, rotation, scale } = nodes[index]
      words.set([index, parent ?? 0xffffffff], offset)
      floats.set(translation ?? [0, 0, 0], offset + 2)
      floats.set(rotation ?? [0, 0, 0, 1], offset + 5)
      floats.set(scale ?? [1, 1, 1], offset + 9)
      finite(floats, offset + 2, 10)
      offset += 12
      order[index] = 2
    }
  }
  for (let joint = 0; joint < palette.length; joint++) {
    const node = palette[joint]
    if (!Number.isInteger(node) || node < 0 || node >= count)
      throw new RangeError('invalid animation joint')
    words[offset] = node
    for (let i = 0; i < 16; i++)
      floats[offset + 1 + i] = inverseBindMatrices?.[joint * 16 + i] ?? identity[i]
    finite(floats, offset + 1, 16)
    offset += 17
  }
  return words
}
