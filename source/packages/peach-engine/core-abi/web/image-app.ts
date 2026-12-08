import { style, styleRecord, type StyleEntry } from '@one/runtime/web/client'
import {
  EventType,
  NODE_NONE,
  NodeKind,
  type PeachCore,
  type PeachSurface,
  type Personality,
} from '@one/runtime/web/coreContract'

// react native Image's resize modes and tint on one screen, each a 56 by 40
// box over a gray fill, for the light web proof to compare with the engine's
// own Image (scripts/debug/peach-image-reference.ts draws the same cases)
export const IMAGE_APP_WIDTH = 320
export const IMAGE_APP_HEIGHT = 120
export const IMAGE_FILL = 0xdddddd

export type ImageCase = {
  left: number
  top: number
  resizeMode: 'cover' | 'contain' | 'stretch' | 'center' | 'repeat'
  // normalized rgba
  tint?: readonly [number, number, number, number]
}
export const IMAGE_BOX = { width: 56, height: 40 }
export const IMAGE_CASES: readonly ImageCase[] = [
  ...(['cover', 'contain', 'stretch', 'center', 'repeat'] as const).map(
    (resizeMode, index) => ({
      left: 8 + index * 62,
      top: 8,
      resizeMode,
    }),
  ),
  { left: 8, top: 60, resizeMode: 'contain', tint: [1, 0, 0, 1] },
  { left: 70, top: 60, resizeMode: 'repeat', tint: [0, 0, 1, 0.5] },
]

export type ImageApp = {
  surface: PeachSurface
  tick(timeMs: number): void
  // load events seen
  loads(): number
}

export function createImageApp(
  core: PeachCore,
  url: string,
  personality: Personality,
): ImageApp {
  const surface = core.createSurface({
    personality,
    width: IMAGE_APP_WIDTH,
    height: IMAGE_APP_HEIGHT,
    scale: 2,
    safeTop: 0,
    safeRight: 0,
    safeBottom: 0,
    safeLeft: 0,
    cornerRadii: [0, 0, 0, 0],
    dark: false,
  })
  let loads = 0
  const txn = core.begin(surface)
  const set = (node: number, entries: StyleEntry[]) =>
    txn.setStyle(node, styleRecord(entries))
  const screen = txn.create(NodeKind.box)
  core.setRoot(surface, screen)
  set(screen, [
    style.point('width', IMAGE_APP_WIDTH),
    style.point('height', IMAGE_APP_HEIGHT),
    style.rgb('backgroundColor', 0xffffff),
  ])
  const resource = core.resourceCreate(url)
  for (const { left, top, resizeMode, tint } of IMAGE_CASES) {
    const image = txn.create(NodeKind.image)
    set(image, [
      style.ordinal('position', 'absolute'),
      style.point('left', left),
      style.point('top', top),
      style.point('width', IMAGE_BOX.width),
      style.point('height', IMAGE_BOX.height),
      style.rgb('backgroundColor', IMAGE_FILL),
      style.ordinal('resizeMode', resizeMode),
      ...(tint ? [{ ...style.number('tintColor', 0), value: tint }] : []),
    ])
    txn.setImage(image, resource)
    txn.insert(screen, image, NODE_NONE)
  }
  txn.commit()
  core.resourceRelease(resource)
  return {
    surface,
    tick(timeMs) {
      for (const event of core.drainEvents())
        if (event.type === EventType.resourceLoaded) loads++
      core.frame(surface, timeMs)
    },
    loads: () => loads,
  }
}
