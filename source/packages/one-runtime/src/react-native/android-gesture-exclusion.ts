// android app-declared system-gesture exclusions. native views publish local
// rectangles; the shell mirror projects them into window coordinates so the
// host can leave an edge gesture with the app before it pilfers the stream.

export interface AndroidGestureExclusionRect {
  x: number
  y: number
  width: number
  height: number
}
