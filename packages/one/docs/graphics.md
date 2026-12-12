---
title: "Graphics"
description: "Draw with WGSL shaders, 2D Canvas drawing, and 3D models."
---

One lets you place WGSL fragment shaders (`UI.Shader`, `UI.ShaderEffect`), 2D Skia drawing (`UI.Canvas`), and 3D views directly alongside or over native platform UI in the same React tree.

`UI.Shader` paints a WGSL fragment in an element's box. Give the box a size and supply a `shade(uv)` function that returns straight RGBA. Coordinates run from zero to one with the origin at the top left.

<DocExample name="shader-canvas" />

```tsx fileName=components/Gradient.tsx
import * as UI from 'one/ui'

export function Gradient() {
  return (
    <UI.Shader
      style={{ width: 240, height: 120 }}
      fallback={<div style={{ width: 240, height: 120, backgroundColor: '#274563' }} />}
      source={`
        fn shade(uv: vec2f) -> vec4f {
          return vec4f(uv.x * 0.4, uv.y * 0.5, 0.65, 1.0);
        }
      `}
    />
  )
}
```

The shader gets `uniforms.resolution` in drawable pixels, `uniforms.pointer` in local normalized coordinates (`-1, -1` when no pointer is over it), and `uniforms.time` in seconds. Set `animated` to draw every frame. Pass more numbers or 2- to 4-component vectors in `uniforms`, including `one/values` values.

`UI.ShaderEffect` adds `sample_backdrop(uv)`. On iOS and macOS the native host samples available underlying layers. On web, pass a canvas ref as `backdrop`. For ordinary browser DOM behind the effect, or when WebGPU is unavailable, supply `fallback`. Android and Linux render the effect's fallback. The effect leaves pointer input to the content underneath.

```tsx fileName=components/Tint.tsx
import * as UI from 'one/ui'
import type { RefObject } from 'react'

export function Tint({ backdrop }: { backdrop?: RefObject<HTMLCanvasElement | null> }) {
  return (
    <UI.ShaderEffect
      backdrop={backdrop}
      style={{ position: 'absolute', inset: 0 }}
      source={`
        fn shade(uv: vec2f) -> vec4f {
          let base = sample_backdrop(uv);
          return vec4f(mix(base.rgb, vec3f(0.18, 0.25, 0.65), 0.2), base.a);
        }
      `}
    />
  )
}
```

With children, `sample_content(uv)` reads the children and is transparent outside their box. While `active` is true or a bound value is nonzero, the shader draws in place of the children. Set `prepare` ahead of time to keep the copy ready, and `overflow` to draw that many points past the children on every side. iOS copies static children once the images inside them have decoded, copies them again whenever they change, and reads a live camera every frame; Android reads a live camera and draws other children unchanged. On both, bound uniforms and `time` advance without running JavaScript per frame. The web, macOS and Linux draw the children unchanged. See [Camera preview](native/camera.md) for a live preview example.

`sample_content` takes the same `uv` as `shade`. With `overflow`, `uv` spans the grown box, `sample_content` is transparent past the children, and `uniforms.content` holds the children's box within it as `x`, `y`, `width` and `height` from 0 to 1.

```tsx components/Crumple.tsx
import { type Value } from 'one'
import * as UI from 'one/ui'
import type { ReactNode } from 'react'

export function Crumple({ amount, ready, children }: {
  amount: Value<number>
  ready: boolean
  children: ReactNode
}) {
  return (
    <UI.ShaderEffect
      active={amount}
      prepare={ready}
      uniforms={{ amount }}
      source={`
        fn shade(uv: vec2f) -> vec4f {
          let pinch = (uv - 0.5) * uniforms.amount * 0.3;
          return sample_content(uv + pinch);
        }
      `}
    >
      {children}
    </UI.ShaderEffect>
  )
}
```

## Canvas

`UI.Canvas` draws 2D with Skia's API. `draw` receives the drawing context and runs again on the next frame after any of `signals` changes, such as a `one/values` value. `UI.Drawing` makes the paints, paths, gradients, pictures and images it draws with. iOS, Android and macOS draw with Skia; the browser draws the same calls with Canvas 2D, so antialiasing and blur can differ slightly. Linux has no Canvas.

```tsx fileName=components/Badge.tsx
import * as UI from 'one/ui'

const { Drawing } = UI

export function Badge() {
  return (
    <UI.Canvas
      width={120}
      height={120}
      draw={(canvas) => {
        const paint = Drawing.Paint()
        paint.setShader(
          Drawing.Shader.MakeLinearGradient(
            { x: 0, y: 0 },
            { x: 120, y: 120 },
            [Drawing.Color('#f59e0b'), Drawing.Color('#7c3aed')],
            null,
            Drawing.TileMode.Clamp,
          ),
        )
        canvas.drawRRect(Drawing.RRectXY(Drawing.XYWHRect(0, 0, 120, 120), 28, 28), paint)
      }}
    />
  )
}
```

The API is the part of Skia every host draws the same: rects, rounded rects, ovals, arcs, lines and paths (`Drawing.Path.MakeFromSVGString`, `Drawing.PathBuilder.Make()`), fills and strokes, blend modes, linear, radial and sweep gradients, blur, intersect and difference clips, layers (`saveLayer` with a paint's alpha), transforms, recorded pictures, and images from `Drawing.loadImage(uri)`. Create paints and paths outside `draw` when they do not change.

On iOS and macOS a canvas replays its picture on the GPU, off the main thread, each time it draws. On Android it rasterizes on the CPU, on the main thread, every pixel of its box. Keep per-pixel work such as a full-box runtime effect, and anything that redraws on every frame across a large box, in `UI.Shader`. The profiler reports a canvas's main-thread time as `drawingMs`.

Text is Skia's paragraph API: `Drawing.ParagraphBuilder.Make({ textStyle, textAlign, maxLines, ellipsis })`, then `pushStyle`, `addText` and `pop` for runs, `build()`, `layout(width)` and `paint(canvas, x, y)`. Each text style names its `color`, and a pushed style replaces the one below it. Styles take font families, size, weight and slant, a height multiplier and letter spacing. Lines break at spaces and newlines, and the browser measures with its own fonts, so line breaks can differ where the fonts do.

## ModelViewer

`ModelViewer` is a React view from `one/game`. Pass mesh handles and optional transforms, colors, and materials in `parts`. It frames the geometry, lights it with a daylight sun and sky, and adds an orbit camera: drag orbits, pinch zooms. Pass `quality` to trade sharpness for speed and `onFrame` to read frame stats. Keep the parts array stable while its contents are unchanged.

```tsx fileName=components/BoxPreview.tsx
import { ModelViewer, Scene, type ModelViewerPart } from 'one/game'

const parts: ModelViewerPart[] = [
  { mesh: Scene.mesh(Scene.geometry.box({ size: [1, 1, 1] })) },
]

export function BoxPreview() {
  return <ModelViewer parts={parts} style={{ width: 320, height: 240 }} />
}
```

For a GLB model, `Scene.glb(bytes)` turns the file's `ArrayBuffer` into parts for the viewer. For an interactive scene with entities and systems, use `World.create()` and `Scene.View`; see [3D and games](game.md). A scene needs WebGPU in the browser or the host's GPU on native.
