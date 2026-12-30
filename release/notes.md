## What's changed

### Features

- Label world render/compute passes and add opt-in per-pass GPU/CPU profiler
- Play touch gestures on Android (onejs/one#1802) by @aleclarson

### Fixes

- Keep the system font for canvas text that names no known family
- Build an app whose function hands an Apple SDK object to itself
- Draw canvas paragraphs in the app's own fonts (onejs/one#1810)
- Let screen readers step a drawn slider and read a selected option (onejs/one#1805, onejs/one#1808)
- Let visually hidden text pass one verify (onejs/one#1809)
- Keep visually hidden text in the accessibility tree (onejs/one#1804) #1668
- Type-check the gradient color mix in time on a busy Mac
- Draw a diagonal LinearGradient the way SwiftUI does
- Keep volumeOutput reflection discard uniform before evalSurface in unlitMain
- Restore early return on AO sky/zero-occlusion and discarded WGSL fragments
- Start the updater in Mac apps built with an update feed (onejs/one#1803)
- Slow resolution recovery while frames still run late
- Wire native per-pass GPU profiler ops on iOS and desktop hosts
- Import notifyReactRenderError from @one/runtime/web/react-client
- Lower render resolution when a third of frames run late
- Report uncaught app render crashes through DevMenuRoot
- Drop queued and decoding sounds across tab switches
- Stop positioned sounds from crashing iPhones
- Suspend background tab audio and discard hidden cues
- Keep a menubar's menu open while the pointer crosses another trigger to reach it
- Resume interrupted WebKit audio on the first gesture
- Preserve quick taps and drop missed autoplay cues
- Give a Paste button its height once iOS sizes it
- Follow a link that is also a popover's trigger
- Keep going when a tap replaces the page's document (onejs/one#1801)
- Read a One element's text from the box that holds it
- Let Detox read the text of a One element

### Performance

- Trim shadow vertex binds, motion diffing, and world renderer scans
- Elide no-op vector writes, single-pass asset sweeps, and destroy stale mesh buffers
- Streamline probe taps, SSR ray loop, TAA resolve, and GGX BRDF
- Cone-cull spot lights in clusters, batch AO depth/upsample loads, and specialize multiply materials
- Skip zero-alpha blended shading and specialize local shadows and probe volumes
- Speed up ambient occlusion contact shadows, traceHalf, and non-main GPU cull
- Interval roughness analysis for SSR/probe specialization and fog/cluster cleanup
- Full-rough PBR specialization, position-only shadow/motion vertices, and survey emitter guard
- Scalar dielectric PBR/IBL, matte spread skip, merged grade pow, and analytic AO limits
- Unroll AO bilateral upsample, cancel AgX gain pow, and halve filteredSky trig
- O(dirty) hierarchy propagation, cached asset lifetime sync, and generalized matte roughness bounds
- Keep opaque HSR separate from discard surfaces, simplify filteredSky, and tighten PCSS and light-probe shading
- Constant-index light probes and shadow cascades, discard zero-AO pixels
- Unroll PCSS shadows and light-probe tetrahedron taps, slim atmosphere/post/PBR shaders
- Slim core/sky/shadow/motion shader modules and cache motion pipelines
- Cut TAA survey/present, SSR march, and ortho shadow overhead
- Hoist bloom clamp bounds, unroll GTAO slices, skip sky contact math, and step voxel DDA index
- Cut unused shadow-atlas lookups in light probes, zero-weight probe taps, and DoF transcendentals
- Use coarsest mesh LOD for far shadow cascades and atlas tiles
- Deduplicate clearcoat SSR raymarching and keep debug gizmos un-tonemapped
- Speed up AO/PBR shaders and fix profiler lifecycle & TBDR timestamps
- Hoist MSAA ray projection in motion blur and skip unused AO normals
- Wait for a drawable without stalling the simulation
- Rest between light grid rebuilds while things move
- Look a SwiftUI control up in static data

### Contributors

- @aleclarson

**Full changelog**: https://github.com/onejs/one/compare/v3.29.0...v3.30.0
