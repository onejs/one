---
title: "WebGPU and Shaders"
description: "Author cross-platform WGSL shaders, layered backdrop effects, 2D Skia Canvas drawing, and 3D scenes across WebGPU, Metal, and Vulkan."
---

One draws GPU graphics with WebGPU on web, Metal on iOS and macOS, and Vulkan on Android and Linux, with no GL wrapper to install:

| API | Purpose |
| --- | --- |
| `UI.Shader` | Renders a WGSL fragment shader in any sized element with `uniforms.resolution`, `uniforms.pointer`, `uniforms.time`, custom number/vector/`one/values` uniforms, and a `fallback` when the shader cannot run. |
| `UI.ShaderEffect` | Runs a shader over existing UI. Without children it exposes `sample_backdrop(uv)` (reading layers behind it or a web `backdrop` canvas) for blur, tint, refraction, and glass; with children it exposes `sample_content(uv)`. |
| `UI.Canvas` & `UI.Drawing` | Skia-shaped 2D API (paths, gradients, layers, blur, images, `ParagraphBuilder` text) drawn with Skia on native and Canvas 2D on web. |
| `one/game` | `ModelViewer` for GLB and procedural meshes with a built-in orbit camera, plus `World` ECS and `Scene.View` for interactive 3D scenes. |

[Shaders, Canvas, and 3D](../graphics.md) has complete examples of each.

## Enabling TypeGPU

Install `typegpu` when you use `one/game` or write TypeGPU shaders. Set `typegpu: true` to enable the shader transform.

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  typegpu: true,
} satisfies OneProjectOptions
```

## Platform backends

| Primitive | Web | iOS | macOS | Android | Linux |
| --- | --- | --- | --- | --- | --- |
| `Shader` | WebGPU | Metal | Metal | Vulkan | Vulkan |
| `ShaderEffect`, backdrop | WebGPU over the `backdrop` canvas | Native layers | Native layers | `fallback` | `fallback` |
| `ShaderEffect`, children | Children unchanged | Metal | Children unchanged | Vulkan | Children unchanged |
| `Canvas` / `Drawing` | Canvas 2D | Skia | Skia | Skia | Skia |
| `one/game` | WebGPU | Metal | Metal | Vulkan | Vulkan |

Give `Shader` and `ShaderEffect` a `fallback` so browsers without WebGPU, and hosts that cannot sample a backdrop, still show something.
