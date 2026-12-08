---
title: "Graphics and 3D"
description: "Build custom 2D drawings with UI.Canvas, WGSL shaders with UI.Shader and ShaderEffect, and 3D views with one/game across web and native."
---

One has three graphics layers built in, with no native rendering library to add: a 2D Skia canvas, WGSL shaders, and a 3D scene, all composable directly alongside or over native platform UI in the same tree. Shaders and 3D run on WebGPU in the browser, Metal on Apple platforms and Vulkan on Android and Linux. The 2D canvas draws with Skia on iOS, Android and macOS and with Canvas 2D in the browser.

## Choose the right graphics primitive

| Need | Primitive | Rendering backend |
| --- | --- | --- |
| Charts, sparklines, badges, vector paths, procedural 2D | `UI.Canvas` + `UI.Drawing` | Skia on iOS, Android and macOS, Canvas 2D on the web; none on Linux |
| Animated gradients, procedural textures, audio visualizers | `UI.Shader` | WGSL fragment shader on the GPU |
| Glass, refraction, distortion or color grading over native UI or backdrops | `UI.ShaderEffect` | WGSL shader with `sample_backdrop(uv)` (iOS, macOS, web canvas) or `sample_content(uv)` wrapping children (iOS, live camera on iOS/Android) |
| 3D previews, GLB models, interactive scenes and games | `ModelViewer`, `Scene`, `World` (`one/game`) | WebGPU on the web, the host GPU on native |

## 2D drawing with `UI.Canvas`

`UI.Canvas` draws with the part of Skia's API every host draws the same (`UI.Drawing`). Create paints and paths that do not change outside `draw`. To redraw on the next frame without a React render, pass `one/values` values in `signals`:

```tsx fileName=components/MeterCanvas.tsx
import * as UI from 'one/ui'

const { Drawing } = UI

const trackPaint = Drawing.Paint()
trackPaint.setColor(Drawing.Color('#27272a'))

export function MeterCanvas({ progress }: { progress: number }) {
  return (
    <UI.Canvas
      width={240}
      height={24}
      draw={(canvas) => {
        const fillPaint = Drawing.Paint()
        fillPaint.setShader(
          Drawing.Shader.MakeLinearGradient(
            { x: 0, y: 0 },
            { x: 240, y: 0 },
            [Drawing.Color('#38bdf8'), Drawing.Color('#818cf8')],
            null,
            Drawing.TileMode.Clamp,
          ),
        )
        canvas.drawRRect(Drawing.RRectXY(Drawing.XYWHRect(0, 0, 240, 24), 12, 12), trackPaint)
        canvas.drawRRect(
          Drawing.RRectXY(Drawing.XYWHRect(0, 0, Math.max(0, Math.min(1, progress)) * 240, 24), 12, 12),
          fillPaint,
        )
      }}
    />
  )
}
```

## WGSL shaders with `UI.Shader`

`UI.Shader` compiles a WGSL `shade(uv: vec2f) -> vec4f` function, with `uv` running from `(0, 0)` at the top left to `(1, 1)` at the bottom right. Set `animated` to redraw every frame, pass numbers or vectors in `uniforms` (`one/values` values included), and give a `fallback` for browsers without WebGPU:

```tsx fileName=components/AuroraBanner.tsx
import * as UI from 'one/ui'

export function AuroraBanner() {
  return (
    <UI.Shader
      animated
      style={{ width: 320, height: 140, borderRadius: 16 }}
      fallback={
        <div
          style={{
            width: 320,
            height: 140,
            borderRadius: 16,
            backgroundColor: '#1e293b',
          }}
        />
      }
      source={`
        fn shade(uv: vec2f) -> vec4f {
          let wave = 0.5 + 0.5 * sin(uv.x * 5.0 + uniforms.time * 1.4);
          return vec4f(0.12 + wave * 0.25, 0.35 + uv.y * 0.3, 0.72, 1.0);
        }
      `}
    />
  )
}
```

## Backdrop shaders

`UI.ShaderEffect` adds `sample_backdrop(uv)`, so the shader can tint, blur or distort what is underneath. Pointer input passes through to the content below.

- On iOS and macOS, the host samples the layers behind the view.
- On the web, pass a `<canvas>` ref as `backdrop`. Over ordinary DOM it draws `fallback`.
- On Android and Linux, it draws `fallback`.

```tsx fileName=components/GlassTint.tsx
import * as UI from 'one/ui'
import type { RefObject } from 'react'

export function GlassTint({ backdrop }: { backdrop?: RefObject<HTMLCanvasElement | null> }) {
  return (
    <UI.ShaderEffect
      backdrop={backdrop}
      style={{ position: 'absolute', inset: 0 }}
      fallback={
        <div
          style={{
            position: 'absolute',
            inset: 0,
            backgroundColor: 'rgba(24, 34, 72, 0.28)',
          }}
        />
      }
      source={`
        fn shade(uv: vec2f) -> vec4f {
          let base = sample_backdrop(uv);
          return vec4f(mix(base.rgb, vec3f(0.18, 0.28, 0.68), 0.22), base.a);
        }
      `}
    />
  )
}
```

## 3D previews and interactive scenes

To show a model the user can orbit, render `ModelViewer` from `one/game` with a stable `parts` array, built from `Scene.geometry` or from a `.glb` file with `Scene.glb`:

```tsx fileName=components/CubePreview.tsx
import { ModelViewer, Scene, type ModelViewerPart } from 'one/game'

const parts: ModelViewerPart[] = [
  { mesh: Scene.mesh(Scene.geometry.box({ size: [1, 1, 1] })) },
]

export function CubePreview() {
  return <ModelViewer parts={parts} style={{ width: 320, height: 240 }} />
}
```

For an interactive scene with entities and per-frame systems, create a world with `World.create()` and mount `Scene.View`. See [3D and games](game.md).

## Related

- [Shaders, Canvas, and 3D reference](graphics.md)
- [3D and games (one/game)](game.md)
- [Stage and skins](stage-and-skins.md)
- [WebGPU](native/webgpu.md)
- [Effects (Blur, EdgeFade, Mask)](native/effects.md)
