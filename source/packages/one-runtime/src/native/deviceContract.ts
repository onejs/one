export type Personality = 0 | 1 | 2

export type PeachDevice = {
  personality: Personality
  width: number
  height: number
  scale: number
  safeTop: number
  safeRight: number
  safeBottom: number
  safeLeft: number
  dark: boolean
  duoPose?: { cover: boolean; landscapeLeft: boolean; hingePartial: boolean }
  cornerRadii: readonly [
    topLeft: number,
    topRight: number,
    bottomRight: number,
    bottomLeft: number,
  ]
}

export type StyleViewport = Pick<PeachDevice, 'width' | 'height' | 'scale' | 'dark'>
