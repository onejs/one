## What's changed

### Features

- Expose aria-rowindex, aria-colindex, aria-rowcount and aria-colcount on native #1416
- Count 4 ms turns, name unattributed main-thread time, drain js samples in batches
- Install apps with extensions on a device, signing each with its own profile #1417
- Give each desktop window its own document.defaultView #1412
- Read an independent snapshot of resident mesh geometry

### Fixes

- Android rendering, text, scheme and logging fixes, plus web and macOS DOM fixes #1422
- Ignore a link to the screen already showing
- Draw Android scrollers that cannot have their own texture in their ancestor's surface #1420
- Push bar-hiding screens inside the active tab's stack
- Give positioned grid rows and cells a view on iOS #1416
- Report dependency declaration errors in one check #1418
- Fire window resize when a macOS window changes size
- Leave the project's test folders out of one check #1415
- Honor immediate auth dismissal and settle each session once
- Restore the browser address after a same-state URL replacement
- Compact browser draws on WebKit
- Give tap-driven value springs their full presentation interval
- Pass customLight into baseShader instead of unbound material
- Detect implicit PerspectiveCamera/OrthographicCamera as opaque for rg11b10ufloat HDR
- Retain opaque depth and carry resolved overlays across cameras
- Allow liquid resolves to feed the depth overlay restore pass
- Preserve WGSL counter semantics when expanding shader loops
- Honor the content box of single-line editors
- Write animation endpoints to gesture-bound values
- Hand off completed layer animations at their destination
- Keep bright highlights finite in half-float scene targets
- Mount direct pan values in the input transaction
- Serialize hosted iOS font loads to bound Swift workers
- Let games render when the preview worker has no audio mixer
- Preserve transparent camera edge coverage under bright lighting
- Handle concurrent Swift kit cache publication
- Release effect and layer textures with their render targets
- Retire touch streams with their observing nodes
- Release replaced scene and camera textures on resize and eviction
- Let the gallery page horizontally before zoom dismissal
- Preserve the intrinsic height of menu triggers
- Prevent iOS Scroll content from shrinking children

### Performance

- Drain js samples every 20 ms of js and ship each other cause's heaviest stack
- Let a mounted native tab's route catch up in a transition
- Keep direct glass built while its view is out of the window
- Encode unchanged source map columns in runs
- Compile iOS artwork alongside the app graph
- Skip source maps for TypeScript declarations in native builds
- Defer Apple compiler probes until native packages or link reuse need them
- Share lighting pipelines between pairs of opaque surfaces
- Compile out the clearcoat lobe for uncoated surfaces
- Specialize alpha discard for masked materials
- Pair sky gradient samples before blending colors
- Share a zero uniform across compact WebKit draws
- Avoid per-frame Map allocation in updateSceneLabels when labels are unchanged
- Skip unused shadow lookups, duplicate ocean fetches, and empty post pixels
- Reuse liquid or MSAA-restore HDR scratch for post effects
- Cap Scene.View backing DPR to host compositor renderDpr
- Pick the sun shadow cascade before filtering
- Use rg11b10ufloat HDR for opaque scenes and bloom
- Use depth16unorm for directional sun shadows and transient reflection depth
- Blend depth overlays on 1x resolved HDR target
- Unroll fixed-count loops in post, motion and occlusion shaders
- Sample the ocean's sun shadow once
- Use transient MSAA attachments and per-target liquid buffers
- Write out fixed-count shader loops when building modules
- Write out the lit shader's sky filter and sun shadow taps
- Reuse resolved MSAA color between post effects
- Reuse batch bindings for compact WebKit draws
- Size shadow maps to active cascades and lights
- Keep blended draws in the main pass when no effect needs the opaque target
- Fetch hosted fonts without Swift dispatch workers
- Share smooth sphere and torus vertices across adjacent faces
- Keep scene effects on same-size canvas notifications
- Discard resolved MSAA color when effects only need depth
- Track changed global transform fields during hierarchy propagation
- Preserve shared WebGPU bindings when importing browser assets
- Reuse draw groups across pose and tint changes
- Reuse pipeline and mesh bindings across adjacent draws

### Docs

- Point Android readers at one dev --target android

**Full changelog**: https://github.com/onejs/one/compare/v3.10.6...v3.11.0
