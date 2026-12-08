export type SpringLeaf = readonly [
  anchorEpochMs: number,
  from: number,
  to: number,
  stiffness: number,
  damping: number,
  mass: number,
  initialVelocity: number,
  restMs: number,
  anchorOffsetMs: number,
]
