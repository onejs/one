---
title: "Stage and skins"
description: "Run apps on a canvas-hosted Stage, embed them in a worker, and restyle them with skins and screen effects."
---

Stage embeds a One app in a canvas on a web page. A worker runs the layout, CSS, input, and painting engine and draws into an offscreen canvas. The page forwards input and mirrors the app's accessibility tree into the DOM. Text fields use browser editing for input methods, selection, and paste.

<DocExample name="oneamp-embed" />

## Start a Stage app

Install One from the [quick start](quick-start.md), then create a Stage app.

```sh
one create my-stage --template stage
cd my-stage
one check
one dev
```

The starter sets `web.renderer` to `'canvas'` in `one.config.ts`. One downloads the matching runtime and copies it into `.one/stage`. For a local runtime, pass `--runtime <directory>` when creating the app. Edit `routes/index.tsx` to change the app drawn in the canvas.

## Embed a Stage in a page

Use the `Stage` component from `one/stage` in the browser page. Build a module worker that calls `runStage` from `one/stage/worker`, and serve it with the matching Stage WebAssembly runtime and font files. Pass the worker's URL as `worker` and give the embedded app a logical width and height.

```tsx fileName=components/ClockStage.web.tsx
import { Stage } from 'one/stage'

export function ClockStage() {
  return <Stage worker="/clock-worker.js" width={320} height={180} fit="contain" />
}
```

In this example, `/clock-worker.js` is the built worker entry below. Place the Stage runtime and a font at the specified URLs.

```tsx fileName=stage/clock-worker.tsx
import { runStage } from 'one/stage/worker'

runStage(() => <main>12:00</main>, {
  wasm: '/one-stage.wasm',
  fonts: [{ src: '/fonts/clock.ttf' }],
})
```

| Fit | Layout |
| --- | --- |
| `contain` | Keep the logical size and scale smoothly into the available space. |
| `pixel` | Keep the logical size and use whole device pixels with nearest-neighbor scaling. |
| `fill` | Lay out the app at the displayed element's size. |

### Embed in static HTML

Serve the standalone script from `one/stage/embed.js` as `one-stage.js`, and put the module worker and the assets it loads on the page's origin.

```html
<script src="/one-stage.js" defer></script>
<one-stage src="/clock-worker.js" width="320" height="180" fit="contain"
  aria-label="Clock"></one-stage>
```

`width` and `height` set the app's logical size and the element's default CSS size; set the displayed size with CSS, as with the React component. The element exposes the same accessibility tree and text editing.

### Apply a screen effect

Set `effect` in the worker's `runStage` options to run a WGSL pass over each composed Stage frame. It takes the same `source` and `uniforms` as [`UI.ShaderEffect`](graphics.md): define `fn shade(uv: vec2f) -> vec4f` and call `sample_backdrop(uv)` to read the frame. `uniforms.resolution`, `uniforms.time` and `uniforms.pointer` are built in. Without WebGPU, Stage shows the frame without the pass.

## Skins

A skin assigns visual rules to named parts of an app. Define the rules with `defineSkin` from `one/skin` and pass the result to `SkinProvider`. Give a One UI part a `skin` prop or wrap a plain element in `Skinned` to expose its role and application state.

```tsx fileName=components/Clock.tsx
import { defineSkin, Skinned, SkinProvider } from 'one/skin'

const clock = defineSkin({
  name: 'clock',
  parts: {
    face: {
      style: {
        padding: 16,
        color: { default: '#14623d', alarm: '#aa2929' },
      },
    },
  },
})

export function Clock({ alarm }: { alarm: boolean }) {
  return (
    <SkinProvider skin={clock}>
      <Skinned skin="face" state={{ alarm }}>
        12:00
      </Skinned>
    </SkinProvider>
  )
}
```

Every One UI part has a name the skin can style without a `skin` prop: the control in lowercase, then the part, as in `button`, `dialog.popup`, `menu.item` and `tabs.tab`. A part without a `skin` prop takes the role of the same name when the skin defines one; `skin="..."` picks another role.

A rule's states are the part's data attributes (`checked`, `open`, `side=top`) and `hover`, `active`, `focus`, `focus-visible` and `focus-within`, joined with `:` as in `checked:hover`. `focus-visible` follows the last input the way Chromium does: a focus ring after a key, never after a tap or click, except in a field that takes typed input. Safari's own `:focus-visible` also matches when a script moves focus after a tap, so a dialog opened by a tap shows no ring on its first control.

A rule can draw a sprite from an image sheet, choose a frame from a strip using numeric state, or draw a nine-slice border. Underlay and overlay layers decorate the part without taking pointer input. Skins can also supply shader layers, bitmap fonts, named motion presets, and sound cues. The app keeps control of labels, actions, and state when the skin changes.
