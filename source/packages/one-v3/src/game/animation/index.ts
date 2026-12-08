import {
  clips,
  encodeClip,
  encodeSkeleton,
  skeletons,
  type AnimationTrack,
  type SkeletonData,
} from './data'
import { installAnimation } from './playback'
import type { AssetOptions } from '../assets'

export { Blend, Player, Skin } from './playback'
export type { AnimationTrack, SkeletonData, SkeletonNode } from './data'

type ClipInput =
  | readonly AnimationTrack[]
  | { glb: ArrayBuffer; animation?: string | number }

async function loadClip(source: ClipInput) {
  if ('glb' in source) {
    const { readGlbClip } = await import('../scene/glbAnimation')
    return encodeClip(readGlbClip(source.glb, source.animation ?? 0))
  }
  return encodeClip(source)
}

export function clip(
  source: ClipInput | (() => Promise<ClipInput>),
  options?: AssetOptions,
): number {
  installAnimation()
  if (typeof source === 'function')
    return clips.register(() => source().then(loadClip), options)
  if ('glb' in source) return clips.register(() => loadClip(source), options)
  return clips.register(encodeClip(source), options)
}

export function skeleton(data: SkeletonData, options?: AssetOptions): number {
  installAnimation()
  return skeletons.register(encodeSkeleton(data), options)
}
